// Small, dependency-free lexical highlighting with incremental line/state caches.
#pragma once
#include <cctype>
#include <string_view>
#include <unordered_set>
#include "workspace.hpp"

namespace cpptui::syntax {
enum class Language { Plain,Markdown,Cpp,Python,Rust,JavaScript,Json,Yaml,Shell,Mermaid,Diff };
inline Language language(std::string name) {
    for(auto&c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if(name=="md"||name=="markdown")return Language::Markdown;
    if(name=="cpp"||name=="c++"||name=="c"||name=="h"||name=="hpp"||name=="cc"||name=="cxx"||name=="hh")return Language::Cpp;
    if(name=="py"||name=="python")return Language::Python;
    if(name=="rs"||name=="rust")return Language::Rust;
    if(name=="js"||name=="ts"||name=="jsx"||name=="tsx"||name=="javascript"||name=="typescript")return Language::JavaScript;
    if(name=="json"||name=="jsonc")return Language::Json;
    if(name=="yaml"||name=="yml"||name=="toml"||name=="ini")return Language::Yaml;
    if(name=="sh"||name=="bash"||name=="zsh"||name=="shell"||name=="makefile"||name=="cmakelists.txt"||name=="cmake")return Language::Shell;
    if(name=="mermaid"||name=="mmd")return Language::Mermaid;
    if(name=="diff"||name=="patch")return Language::Diff;
    return Language::Plain;
}
inline Language for_path(std::string_view path) {
    auto slash=path.find_last_of("/\\");if(slash!=path.npos)path.remove_prefix(slash+1);
    if(path=="Makefile"||path=="CMakeLists.txt")return language(std::string(path));
    auto dot=path.find_last_of('.');return dot==path.npos?Language::Plain:language(std::string(path.substr(dot+1)));
}
inline const char* name(Language value) {
    switch(value){
    case Language::Plain:return "TEXT";case Language::Markdown:return "MD";case Language::Cpp:return "C++";
    case Language::Python:return "PY";case Language::Rust:return "RUST";case Language::JavaScript:return "JS/TS";
    case Language::Json:return "JSON";case Language::Yaml:return "YAML";case Language::Shell:return "SHELL";
    case Language::Mermaid:return "MERMAID";case Language::Diff:return "DIFF";
    }return "TEXT";
}
struct Palette {
    Style text=Style{}.fg(Color::rgb(242,245,255));
    Style keyword=Style{}.fg(Color::rgb(87,155,255)).bold();
    Style string=Style{}.fg(Color::rgb(160,202,255));
    Style number=Style{}.fg(Color::rgb(255,76,97));
    Style comment=Style{}.fg(Color::rgb(139,158,191)).italic();
    Style punctuation=Style{}.fg(Color::rgb(139,158,191));
    Style function=Style{}.fg(Color::rgb(160,202,255)).bold();
};
enum class Carry { None,BlockComment,TripleSingle,TripleDouble,Template };
struct State {
    Carry carry=Carry::None;
    bool fenced=false;
    Language fence_language=Language::Plain;
    char fence='`';std::size_t fence_length=3;
    friend bool operator==(const State&,const State&)=default;
};
inline void append(Line&line,std::string_view value,Style style) {
    if(value.empty())return;
    if(!line.spans.empty()&&line.spans.back().style==style)line.spans.back().content+=value;
    else line.spans.emplace_back(std::string(value),style);
}
inline bool identifier(unsigned char c){return std::isalnum(c)||c=='_'||c>=128;}
inline bool keyword(std::string_view word,Language kind) {
    static const std::unordered_set<std::string_view> cpp{
        "alignas","alignof","asm","auto","bool","break","case","catch","char","char8_t","char16_t","char32_t","class","concept","const","consteval","constexpr","constinit","const_cast","continue","co_await","co_return","co_yield","decltype","default","delete","do","double","dynamic_cast","else","enum","explicit","export","extern","false","float","for","friend","if","inline","int","long","mutable","namespace","new","noexcept","nullptr","operator","override","private","protected","public","register","reinterpret_cast","requires","return","short","signed","sizeof","static","static_assert","static_cast","struct","switch","template","this","thread_local","throw","true","try","typedef","typeid","typename","union","unsigned","using","virtual","void","volatile","wchar_t","while","include","define","ifdef","ifndef","endif","pragma"};
    static const std::unordered_set<std::string_view> python{
        "False","None","True","and","as","assert","async","await","break","class","continue","def","del","elif","else","except","finally","for","from","global","if","import","in","is","lambda","nonlocal","not","or","pass","raise","return","try","while","with","yield","match","case","self"};
    static const std::unordered_set<std::string_view> rust{
        "as","async","await","break","const","continue","crate","dyn","else","enum","extern","false","fn","for","if","impl","in","let","loop","match","mod","move","mut","pub","ref","return","self","Self","static","struct","super","trait","true","type","unsafe","use","where","while","bool","str","String","usize","i32","u32","u64","Option","Result","Some","None","Ok","Err"};
    static const std::unordered_set<std::string_view> js{
        "async","await","break","case","catch","class","const","continue","debugger","default","delete","do","else","enum","export","extends","false","finally","for","from","function","if","implements","import","in","instanceof","interface","let","new","null","of","private","protected","public","return","static","super","switch","this","throw","true","try","type","typeof","undefined","var","void","while","with","yield","string","number","boolean","readonly"};
    static const std::unordered_set<std::string_view> shell{
        "if","then","else","elif","fi","for","while","do","done","case","esac","in","function","return","local","export","readonly","source","set","unset","echo","printf","add_executable","target_link_libraries","project","cmake_minimum_required","find_package","include","endif","endforeach"};
    if(kind==Language::Cpp)return cpp.contains(word);
    if(kind==Language::Python)return python.contains(word);
    if(kind==Language::Rust)return rust.contains(word);
    if(kind==Language::JavaScript)return js.contains(word);
    if(kind==Language::Shell)return shell.contains(word);
    if(kind==Language::Json||kind==Language::Yaml)return word=="true"||word=="false"||word=="null"||word=="yes"||word=="no"||word=="on"||word=="off";
    return false;
}
inline Line code(std::string_view value,Language kind,State&state,const Palette&palette) {
    Line result;
    std::size_t i=0;
    auto emit=[&](std::size_t end,Style style){append(result,value.substr(i,end-i),style);i=end;};
    while(i<value.size()) {
        if(state.carry!=Carry::None){
            std::string_view close=state.carry==Carry::BlockComment?"*/":state.carry==Carry::TripleSingle?"'''":state.carry==Carry::TripleDouble?"\"\"\"":"`";
            auto end=value.find(close,i);
            auto style=state.carry==Carry::BlockComment?palette.comment:palette.string;
            if(end==value.npos){emit(value.size(),style);break;}
            emit(end+close.size(),style);state.carry=Carry::None;continue;
        }
        auto rest=value.substr(i);unsigned char c=value[i];
        if((kind==Language::Cpp||kind==Language::Rust||kind==Language::JavaScript||kind==Language::Json)&&rest.starts_with("//")){emit(value.size(),palette.comment);break;}
        if((kind==Language::Python||kind==Language::Yaml||kind==Language::Shell)&&c=='#'){emit(value.size(),palette.comment);break;}
        if(kind==Language::Mermaid&&rest.starts_with("%%")){emit(value.size(),palette.comment);break;}
        if((kind==Language::Cpp||kind==Language::Rust||kind==Language::JavaScript||kind==Language::Json)&&rest.starts_with("/*")){
            auto end=value.find("*/",i+2);if(end==value.npos){state.carry=Carry::BlockComment;emit(value.size(),palette.comment);break;}
            emit(end+2,palette.comment);continue;
        }
        if(kind==Language::Python&&(rest.starts_with("'''")||rest.starts_with("\"\"\""))){
            auto quote=rest.substr(0,3);auto end=value.find(quote,i+3);
            if(end==value.npos){state.carry=quote[0]=='\''?Carry::TripleSingle:Carry::TripleDouble;emit(value.size(),palette.string);break;}
            emit(end+3,palette.string);continue;
        }
        if(c=='"'||c=='\''||(c=='`'&&kind==Language::JavaScript)){
            if(c=='\''&&kind==Language::Rust&&i+1<value.size()&&std::isalpha(static_cast<unsigned char>(value[i+1]))&&(i+2>=value.size()||value[i+2]!='\'')){emit(i+1,palette.punctuation);continue;}
            auto end=i+1;bool terminated=false;
            while(end<value.size()){if(value[end]=='\\'){end=std::min(end+2,value.size());continue;}if(value[end++]==c){terminated=true;break;}}
            auto style=palette.string;
            auto after=end;while(after<value.size()&&std::isspace(static_cast<unsigned char>(value[after])))++after;
            if(kind==Language::Json&&after<value.size()&&value[after]==':')style=palette.keyword;
            if(c=='`'&&!terminated)state.carry=Carry::Template;
            emit(end,style);continue;
        }
        if(std::isdigit(c)&&(i==0||!identifier(static_cast<unsigned char>(value[i-1])))){
            auto end=i+1;while(end<value.size()){
                auto n=static_cast<unsigned char>(value[end]);
                if(std::isalnum(n)||n=='_'||n=='.')++end;
                else if((n=='+'||n=='-')&&end>i&&(value[end-1]=='e'||value[end-1]=='E'))++end;
                else break;
            }emit(end,palette.number);continue;
        }
        if(identifier(c)&&!std::isdigit(c)){
            auto end=i+1;while(end<value.size()&&(identifier(static_cast<unsigned char>(value[end]))||(kind==Language::Mermaid&&value[end]=='-'&&end+1<value.size()&&identifier(static_cast<unsigned char>(value[end+1])))))++end;
            auto word=value.substr(i,end-i);auto style=palette.text;
            auto after=end;while(after<value.size()&&std::isspace(static_cast<unsigned char>(value[after])))++after;
            if(keyword(word,kind))style=palette.keyword;
            else if(kind==Language::Mermaid){style=word=="flowchart"||word=="graph"||word=="stateDiagram-v2"||word=="state"||word=="direction"||word=="subgraph"||word=="end"||word=="as"||word=="TD"||word=="LR"?palette.keyword:palette.string;}
            else if(kind==Language::Yaml&&after<value.size()&&value[after]==':')style=palette.keyword;
            else if(after<value.size()&&value[after]=='(')style=palette.function;
            emit(end,style);continue;
        }
        if(kind==Language::Mermaid&&(c=='-'||c=='>'||c=='='||c=='|')){emit(i+1,palette.number);continue;}
        if(std::isspace(c)){emit(i+1,palette.text);continue;}
        emit(i+1,palette.punctuation);
    }
    return result;
}
inline Line markdown(std::string_view value,State&state,const Palette&palette) {
    auto start=value.find_first_not_of(" \t");auto trimmed=start==value.npos?std::string_view{}:value.substr(start);
    if(trimmed.starts_with("```")||trimmed.starts_with("~~~")){
        auto fence=trimmed[0];std::size_t count=0;while(count<trimmed.size()&&trimmed[count]==fence)++count;
        if(!state.fenced){
            state.fenced=true;state.fence=fence;state.fence_length=count;state.carry=Carry::None;
            auto info=trimmed.substr(count);auto end=info.find_first_of(" \t");state.fence_language=language(std::string(info.substr(0,end)));
        }else if(state.fence==fence&&count>=state.fence_length){state.fenced=false;state.carry=Carry::None;}
        return Line(Span(std::string(value),palette.keyword));
    }
    if(state.fenced)return state.fence_language==Language::Plain?Line(Span(std::string(value),palette.string)):code(value,state.fence_language,state,palette);
    Line result;std::size_t i=0;
    if(!trimmed.empty()&&trimmed.front()=='#')return Line(Span(std::string(value),palette.keyword));
    if(trimmed.starts_with("---")||trimmed.starts_with("***"))return Line(Span(std::string(value),palette.punctuation));
    while(i<value.size()){
        auto rest=value.substr(i);
        if(rest.starts_with("<!--")){auto end=value.find("-->",i+4);append(result,value.substr(i,end==value.npos?value.size()-i:end+3-i),palette.comment);if(end==value.npos)break;i=end+3;continue;}
        if(value[i]=='`'){
            auto end=value.find('`',i+1);if(end!=value.npos){append(result,value.substr(i,end+1-i),palette.string);i=end+1;continue;}
        }
        if(rest.starts_with("**")||rest.starts_with("__")){
            auto end=value.find(rest.substr(0,2),i+2);if(end!=value.npos){append(result,value.substr(i,end+2-i),palette.text.bold());i=end+2;continue;}
        }
        if(value[i]=='['){
            auto end=value.find(']',i+1);if(end!=value.npos&&end+1<value.size()&&value[end+1]=='('){
                auto close=value.find(')',end+2);if(close!=value.npos){append(result,value.substr(i,end+1-i),palette.keyword.underlined());append(result,value.substr(end+1,close-end),palette.comment);i=close+1;continue;}
            }
        }
        auto style=palette.text;
        if(i==start&&(value[i]=='-'||value[i]=='*'||value[i]=='+'||value[i]=='>'))style=palette.keyword;
        if(trimmed.starts_with(">")&&i>start)style=palette.comment;
        append(result,value.substr(i,1),style);++i;
    }
    return result;
}
inline Line highlight(std::string_view value,Language kind,State&state,const Palette&palette={}) {
    if(kind==Language::Plain)return Line(Span(std::string(value),palette.text));
    if(kind==Language::Markdown)return markdown(value,state,palette);
    if(kind==Language::Diff){
        auto style=value.starts_with("+++")||value.starts_with("---")||value.starts_with("@@")?palette.keyword:
            value.starts_with('+')?palette.string:value.starts_with('-')?palette.number:palette.comment;
        return Line(Span(std::string(value),style));
    }
    return code(value,kind,state,palette);
}
class Highlighter {
public:
    explicit Highlighter(Language kind=Language::Plain,Palette palette={}):kind_(kind),palette_(std::move(palette)){}
    void reset(Language kind){kind_=kind;rows_.clear();dirty_=known_=dirty_end_=0;}
    Language language()const{return kind_;}
    // Call once after replacing a contiguous range of source lines.
    void invalidate(std::size_t row,std::size_t removed,std::size_t added){
        if(rows_.empty())return;
        row=std::min(row,rows_.size());removed=std::min(removed,rows_.size()-row);
        if(removed==added){for(auto i=row;i<row+removed;++i)rows_[i].valid=false;}
        else{rows_.erase(rows_.begin()+row,rows_.begin()+row+removed);rows_.insert(rows_.begin()+row,added,Cached{});}
        dirty_=std::min(dirty_,row);
        if(known_>row)known_=known_>=row+removed?known_-removed+added:row+added;
        known_=std::min(known_,rows_.size());
        dirty_end_=removed==added?std::max(dirty_end_,std::min(known_,row+added)):known_;
    }
    const Line& line(const Text&text,std::size_t row){
        static const Line empty;
        if(row>=text.lines.size())return empty;
        if(rows_.size()!=text.lines.size()){rows_.resize(text.lines.size());dirty_=known_=dirty_end_=0;}
        if(row<dirty_&&rows_[row].valid)return rows_[row].styled;
        std::size_t i=std::min(dirty_,known_);
        State state=i?rows_[i-1].after:State{};
        while(i<=row){
            auto raw=EditorState::content(text.lines[i]);auto&cache=rows_[i];
            if(cache.valid&&cache.raw==raw&&cache.before==state){
                if(i<dirty_end_){state=cache.after;dirty_=++i;continue;}
                dirty_=std::max(i+1,known_);
                if(row<dirty_)return rows_[row].styled;
                i=dirty_;state=i?rows_[i-1].after:State{};continue;
            }
            cache.raw=std::move(raw);cache.before=state;cache.styled=highlight(cache.raw,kind_,state,palette_);cache.after=state;cache.valid=true;
            known_=std::max(known_,i+1);dirty_=++i;if(dirty_>=dirty_end_)dirty_end_=0;
        }
        return rows_[row].styled;
    }
private:
    struct Cached {std::string raw;Line styled;State before,after;bool valid=false;};
    Language kind_;Palette palette_;std::vector<Cached> rows_;std::size_t dirty_=0,known_=0,dirty_end_=0;
};
/// Clip styled text by terminal columns while expanding real tabs; retain token colors.
inline Line viewport(const Line&line,std::size_t left,std::size_t width){
    Line result;std::size_t cell=0;
    for(const auto&span:line.spans){std::string_view rest=span.content;
        while(!rest.empty()){
            auto cp=detail::decode_utf8(rest);auto w=cp.value=='\t'?4-cell%4:detail::codepoint_width(cp.value);
            if(w==0){if(cell>left&&!result.spans.empty()&&cp.value>=32&&cp.value!=127)result.spans.back().content.append(rest.substr(0,cp.bytes));}
            else if(cell+w>left&&cell<left+width){
                if(cp.value=='\t'||cell<left||cell+w>left+width){auto count=std::min(cell+w,left+width)-std::max(cell,left);append(result,std::string(count,' '),span.style);}
                else append(result,rest.substr(0,cp.bytes),span.style);
            }
            cell+=w;rest.remove_prefix(cp.bytes);if(cell>left+width)return result;
        }
    }return result;
}
} // namespace cpptui::syntax
