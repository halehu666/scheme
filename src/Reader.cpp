#include "Reader.h"
#include "Exception.h"

#include <stdexcept>

namespace Lexer {
    namespace{
        constexpr char k_special_intitial[] = "!$%&*/:<=>?^_~";
        //能作为标识符开头的特殊字符
        bool is_special_initial(char ch){
            for(const char *p = k_special_intitial; *p != '\0';++ p){
                if(*p == ch) return true;
            }
            return false;
        }
        int digit_value(char ch){
            if(ch >= '0' && ch <= '9') return ch - '0';
            if(ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            if(ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
            return -1;
        }
    }
    bool validSymbol(const std::string& symbol)
    {
        // TODO Reader: Which ordinary and peculiar identifiers are valid?
        if(symbol.empty()) return false;
        if(symbol.size() == 1 && CharSets::is_peculiar_identifier(symbol[0]))
            return true;
        if(symbol == "...") return true;
        if(!CharSets::is_initial(symbol[0])) return false;
        for(std::size_t p = 1; p < symbol.size(); ++ p){
            const char ch = symbol[p];
            if(CharSets::is_initial(ch) || CharSets::is_digit(ch)
            || CharSets::is_special_subsequent(ch)){
                continue;
            }
            return false;
        }
        return true;
    }
    bool CharSets::is_digit(char ch)
    {
        // TODO Reader: Which characters are ASCII decimal digits?
        return ch >= '0' && ch <= '9';
    }

    bool CharSets::is_hex_digit(char ch)
    {
        // TODO Reader: Which characters are hexadecimal digits?
        return digit_value(ch) >= 0 && digit_value(ch) <= 15;
    }

    bool CharSets::is_initial(char ch)
    {
        // TODO Reader: Which characters may begin an identifier?
        return is_special_initial(ch) || (ch >= 'a' && ch <= 'z')
        || (ch >= 'A' && ch <= 'Z');
    }

    bool CharSets::is_special_subsequent(char ch)
    {
        // TODO Reader: Which punctuation may follow an identifier's first character?
        return is_special_initial(ch) || ch == '+' || ch == '-' || ch == '.' || ch == '@';
    }

    bool CharSets::is_peculiar_identifier(char ch)
    {
        // TODO Reader: Which single special characters are identifiers?
        return ch == '+' || ch == '-';
    }

    bool CharSets::is_delimiter(char ch)
    {
        // TODO Reader: Which whitespace and punctuation characters delimit tokens?
        switch(ch){
            case ' ': case '\t': case '\n': case '\r': case '\v':
            case '(': case ')':
            case '"':
            case ';':
            case '\'': case '`': case ',':
                return true;
            default:
                return false;
        }
    }

    bool digit_check(size_t radix, char ch)
    {
        // TODO Reader: How should a digit be checked against the selected radix?
        const int val = digit_value(ch);
        if(val < 0) return false;
        return static_cast<size_t>(val) < radix;
    }

    std::optional<std::variant<int, std::pair<int, int>>>
    validNumber(const std::string& num)
    {
        // TODO Reader: How should integers and exact rational numbers be distinguished?
        using res = std::optional<std::variant<int, std::pair<int,int>>>;
        //为这个类型的变量起了一个别名叫res
        std::size_t pos = 0;
        bool neg = false;
        if(pos < num.size() && (num[0] == '+' || num[0] == '-')){
            neg = (num[0] == '-');
            ++ pos;
        }
        if(pos == num.size()) return std::nullopt;
        auto get_decimal = [](const std::string& txt,std::size_t beg,
        std::size_t end,long long &out){
            if(beg >= end) return false;
            long long val = 0;
            for(std::size_t i=beg;i<end;i++){
                if(!CharSets::is_digit(txt[i])) return false;
                val = val * 10 + txt[i] - '0';
                if(val > INT_MAX) return false;
            }
            out = val;
            return true;
        };
        const std::size_t cut = num.find('/',pos);
        if(cut == std::string::npos){
            long long v;
            if(!get_decimal(num,pos,num.size(),v))
               return std::nullopt;
            if(neg) v = -v;
            if(v < INT_MIN) return std::nullopt;
            return static_cast<int>(v);
        }
        long long up = 0,down = 0;
        if(!get_decimal(num,pos,cut,up)) return std::nullopt;
        if(!get_decimal(num,cut+1,num.size(),down)) return std::nullopt;
        if(down == 0) return std::nullopt;
        if(neg) up = -up;
        if(up < INT_MIN) return std::nullopt;
        return std::make_pair(static_cast<int>(up),static_cast<int>(down));
    }
}

namespace Reader {
    using Lexer::CharSets;             // 让下面的辅助函数可以直接写 CharSets::xxx
    namespace{
        bool is_whitespace(char ch){
            return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'
            || ch == '\f' || ch == '\v';
        }
        void skip(CharStream& in){
            while(true){
                const int ch = in.peek();
                if(ch == -1) return;
                if(is_whitespace(ch)){
                    in.get(); continue;
                }
                if(ch == ';'){
                    while(in.peek() != -1 && in.get() != '\n'){}
                    continue;
                }
                return;
            }
            return;
        }

        [[noreturn]] void invalid(const std::string& message) 
        {
            throw SchemeException::Invalid_Token(message);
        }

        std::string read_token(CharStream& in){
            std::string token;
            while(true){
                const int ch = in.peek();
                if(ch == -1) break;
                if(CharSets::is_delimiter(static_cast<char>(ch))) break;
                token.push_back(static_cast<char>(ch));
                in.get();
            }
            return token;
        }
        //把token分类成数字/符号
        Datum_Utility::Datum classify_token(const std::string& token){
            if(token.empty()) invalid("empty token");
            const bool looks_num = CharSets::is_digit(token[0]) || (token[0] == '+'
            || token[0] == '-') && token.size() > 1 && CharSets::is_digit(token[1]);
            if(looks_num){
                const auto tmp = Lexer::validNumber(token);
                if(!tmp) invalid("invalid number literal: " + token);
                //*tmp才能取出optional这个盒子里面的东西
                if(const auto* tnum = std::get_if<int>(&*tmp)){
                    return Datum_Utility::Datum(new Datum_Utility::IntegerDatum(*tnum));
                }
                const auto& frac = std::get<std::pair<int,int>>(*tmp);
                return Datum_Utility::Datum(new Datum_Utility::RationalNumberDatum(frac));
            }
            if(!Lexer::validSymbol(token)){
                invalid("invalid token: " + token);
            }
            return Datum_Utility::Datum(new Datum_Utility::SymbolDatum(token));
        }

        // 读一个字符串字面量。进入本函数时，当前字符是开头的双引号
        Datum_Utility::Datum read_string(CharStream& in){
            in.get();
            std::string content = "";
            while(true){
                const int ch = in.get();
                if(ch == -1){
                    throw SchemeException::Reading_Error("unterminated string");
                }
                if(ch == '"') break;
                if(ch == '\\'){
                    const int nxt = in.get();
                    if(nxt == -1){
                        throw SchemeException::Reading_Error("escape at end of input");
                    }
                    switch(nxt){
                        case 'n': content.push_back('\n'); break;
                        case 't': content.push_back('\t'); break;
                        case '"': content.push_back('"'); break;
                        case '\\': content.push_back('\\'); break;
                        default: invalid("invalid escape sequence");
                    }
                    continue;
                }
                content.push_back(static_cast<char>(ch));
            }
            return Datum_Utility::Datum(new Datum_Utility::StringDatum(content));
        }

        // 读一个字符字面量。进入本函数时，'#' 和 '\\' 都已经消费掉了。
        // 项目只支持「单字符」形式：#\a、#\( ...
        Datum_Utility::Datum read_character(CharStream& in){
            const int ch = in.get();
            if(ch == -1){
                throw SchemeException::Reading_Error("character literal without a character");
            }
            // 要求字符之后是分隔符或 EOF：这样 `#\space` 这类「命名字符」会明确报错，
            // 而不是被悄悄拆成字符 #\s 和符号 pace。
            const int nxt = in.peek();
            if(nxt != -1 && !CharSets::is_delimiter(static_cast<char>(nxt))){
                invalid("multi-character character literal is not supported");
            }
            return Datum_Utility::Datum(new Datum_Utility::CharacterDatum(static_cast<char>(ch)));
        }

         // 读 '#' 开头的字面量：#t / #f / #\x / #b1010 / #o17 / #d42 / #x2a
        Datum_Utility::Datum read_sharp(CharStream& in){
            in.get();
            const int ch = in.peek();
            if(ch == -1){
                throw SchemeException::Reading_Error("unexpected end of input after '#'");
            }
            if(ch == '\\'){
                in.get();
                return read_character(in);
            }
            if(ch == 't' || ch == 'T' || ch == 'F' || ch == 'f'){
                in.get();
                const int nxt = in.peek();
                if(nxt != -1 && !CharSets::is_delimiter(static_cast<char>(nxt))){
                    invalid("boolean literal must be followed by a delimiter");
                }
                bool flag = (ch == 't' || ch == 'T');
                return Datum_Utility::Datum(new Datum_Utility::BooleanDatum(flag));
            }
            size_t radix = 0;
            switch(ch){
                case 'b': case 'B': radix = 2; break;
                case 'o': case 'O': radix = 8; break;
                case 'd': case 'D': radix = 10; break;
                case 'x': case 'X': radix = 16; break;
                default:
                    invalid("unsupported '#' syntax");
            }
            in.get();
            bool neg = false,saw_digit = false;
            long long res = 0;
            const int sign = in.peek();
            if(sign == '+' || sign == '-'){
                neg = (sign == '-');
                in.get();
            }
            while(true){
                const int ch = in.peek();
                if(ch == -1 || CharSets::is_delimiter(static_cast<char>(ch))){
                    break;
                }
                if(!Lexer::digit_check(radix,static_cast<char>(ch))){
                    invalid("digit is invalid for the given radix");
                }
                int num = 0;
                if(ch >= '0' && ch <= '9') num = ch - '0';
                else if(ch >= 'a' && ch <= 'z') num = ch - 'a' + 10;
                else if(ch >= 'A' && ch <= 'Z') num = ch - 'A' + 10;
                res = res * static_cast<long long>(radix) + num;
                if(res > INT_MAX){
                    invalid("radix literal is out of range");
                }
                saw_digit = true;
            }
            if(!saw_digit) invalid("radix literal has no digits");
            if(neg) res = -res;
            return Datum_Utility::Datum(new Datum_Utility::IntegerDatum(static_cast<int>(res)));
        }

        Datum_Utility::Datum wrap_up(const char* key,const Datum_Utility::Datum& body){
            Datum_Utility::Datum inner(
                new Datum_Utility::PairDatum(std::make_pair(
                    body,Datum_Utility::NilAccessor::nil_datum()
                ))
            );
            return Datum_Utility::Datum(new Datum_Utility::PairDatum(
                std::make_pair(
                    Datum_Utility::Datum(new Datum_Utility::SymbolDatum(key)),inner)
            ));
        }

        Datum_Utility::Datum read_list(CharStream& in){
            std::vector <Datum_Utility::Datum> elements;
            Datum_Utility::Datum tail = Datum_Utility::NilAccessor::nil_datum();
            while(true){
                skip(in);
                const int ch = in.peek();
                if(ch == -1){
                    throw SchemeException::Reading_Error("unterminated list");
                }
                if(ch == ')'){
                    in.get();
                    break;
                }
                if(ch == '.'){
                    in.get();
                    const int nxt = in.peek();
                    if(nxt == -1 || CharSets::is_delimiter(nxt)){
                        if(elements.empty()){
                            throw SchemeException::Unexpected_Token(
                                "dot before any list element");
                        }
                        tail = read_datum(in);
                        skip(in);
                        if(in.peek() != ')'){
                            throw SchemeException::Unexpected_Token(
                                "exactly one datum may follow the dot");
                        }
                        in.get();
                        break;
                    }
                    //点后面不是分隔符，那就是点点点这种东西
                    const std::string token = "." + read_token(in);
                    elements.push_back(classify_token(token));
                    continue;
                }
                elements.push_back(read_datum(in));
            }
            for(auto it = elements.rbegin();it != elements.rend();++ it){
                tail = Datum_Utility::Datum(
                    new Datum_Utility::PairDatum(std::make_pair(*it,tail))
                );
            }
            return tail;
        }
    }
    
    CharStream::CharStream(std::istream& input) : in_(input) {}

    int CharStream::peek() const
    {
        return in_.peek();
    }

    int CharStream::get()
    {
        const int character = in_.get();
        if (character == '\n') ++line_;
        return character;
    }

    Datum read_datum(CharStream& in)
    {
        // TODO Reader: How should atoms, lists, comments, and abbreviations be read?
        skip(in);
        const int ch = in.peek();
        if(ch == -1){
             throw SchemeException::Reading_Error("unexpected end of input");
        }
        switch(static_cast<char>(ch)){
            case '(':
                in.get();
                return read_list(in);
            case ')':
                throw SchemeException::Unexpected_Token("unexpected ')'");
            case '"':
                return read_string(in);
            case '#':
                return read_sharp(in);
            case '\'':
                in.get();
                return wrap_up("quote",read_datum(in));
            case ',':
                in.get();
                if(in.peek() == '@'){
                    in.get();
                    return wrap_up("unquote-splicing",read_datum(in));
                }
                return wrap_up("unquote",read_datum(in));
            case '`':
                in.get();
                return wrap_up("quasiquote",read_datum(in));
            default:
                return classify_token(read_token(in));
        }
    }
}
