#include "Expander.h"
#include "Exception.h"
#include <algorithm>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Expander {
    namespace{
        using namespace Datum_Utility;
        [[noreturn]] void fail(const std::string& message)
        {
            throw SchemeException::Expander_Error(message);
        }
        // 判断 Datum 是不是 symbol。
        bool is_symbol(const Datum& datum)
        {
            return datum.getType() == Datum_Type::D_Symbol;
        }
        // 判断 Datum 是不是 Pair；空表不是 Pair。
        bool is_pair(const Datum& datum)
        {
            return datum.getType() == Datum_Type::D_Pair;
        }
        // 判断 Datum 是不是空表 ()。
        bool is_nil(const Datum& datum)
        {
            return datum.getType() == Datum_Type::D_NIL;
        }
        // 取出 SymbolDatum 里的名字；调用前必须确认是 symbol。
        std::string symbol_name(const Datum& datum)
        {
            return std::static_pointer_cast<SymbolDatum>(datum.base)->value;
        }
        // 用字符串构造一个符号 Datum。
        Datum make_symbol(const std::string& name)
        {
            return Datum(new SymbolDatum(name));
        }
        // 构造 #t / #f。
        Datum make_boolean(bool value)
        {
            return Datum(new BooleanDatum(value));
        }
        // 构造 Pair(car, cdr)。
        Datum make_pair(Datum car, Datum cdr)
        {
            return Datum(new PairDatum(std::make_pair(std::move(car), std::move(cdr))));
        }
        // 按顺序把 items 串成列表，并接上尾巴 tail。
        // 例如 make_list({1,2,3}, nil) => (1 2 3)。
        Datum make_list(const std::vector<Datum>& items, Datum tail)
        {
            Datum result = std::move(tail);
            for (auto it = items.rbegin(); it != items.rend(); ++it) {
                result = make_pair(*it, result);
            }
            return result;
        }
        // 构造 proper list。
        Datum make_list(const std::vector<Datum>& items)
        {
            return make_list(items, NilAccessor::nil_datum());
        }
        // 取出 Pair 的 (car, cdr)；调用前必须确认是 Pair。
        std::pair<Datum, Datum> pair_cell(const Datum& datum)
        {
            return std::static_pointer_cast<PairDatum>(datum.base)->value;
        }
        // 把一个点对/列表拆成：
        //   first  = 所有 car，按出现顺序
        //   second = 最后一个非 Pair 的 cdr（proper list 的尾是 nil）
        //
        // 例：
        //   (1 2 3)   -> { {1,2,3}, () }
        //   (1 2 . 3) -> { {1,2},   3  }
        //   ()        -> { {},      () }
        std::pair<std::vector<Datum>, Datum> split_list(const Datum& datum)
        {
            std::vector<Datum> elements;
            Datum current = datum;
            while (is_pair(current)) {
                const auto cell = pair_cell(current);
                elements.push_back(cell.first);
                current = cell.second;
            }
            return {std::move(elements), std::move(current)};
        }
        // 结构相等比较，用于 pattern 中的字面量匹配。
        // 不用于 Scheme 的 equal? 原语；这里只处理宏模式需要的 Datum 形状。
        bool datum_equal(const Datum& a, const Datum& b)
        {
            if (a.getType() != b.getType()) {
                return false;
            }
            switch (a.getType()) {
            case Datum_Type::D_Boolean:
                return std::static_pointer_cast<BooleanDatum>(a.base)->value
                    == std::static_pointer_cast<BooleanDatum>(b.base)->value;
            case Datum_Type::D_Integer:
                return std::static_pointer_cast<IntegerDatum>(a.base)->value
                    == std::static_pointer_cast<IntegerDatum>(b.base)->value;
            case Datum_Type::D_Rational: {
                const auto left = std::static_pointer_cast<RationalNumberDatum>(a.base)->value;
                const auto right = std::static_pointer_cast<RationalNumberDatum>(b.base)->value;
                return left == right;
            }
            case Datum_Type::D_Character:
                return std::static_pointer_cast<CharacterDatum>(a.base)->value
                    == std::static_pointer_cast<CharacterDatum>(b.base)->value;
            case Datum_Type::D_String:
                return std::static_pointer_cast<StringDatum>(a.base)->value
                    == std::static_pointer_cast<StringDatum>(b.base)->value;
            case Datum_Type::D_Symbol:
                return std::static_pointer_cast<SymbolDatum>(a.base)->value
                    == std::static_pointer_cast<SymbolDatum>(b.base)->value;
            case Datum_Type::D_Pair: {
                const auto left = pair_cell(a);
                const auto right = pair_cell(b);
                return datum_equal(left.first, right.first)
                    && datum_equal(left.second, right.second);
            }
            case Datum_Type::D_NIL:
                return true;
            default:
                // 过程、Void 等没有结构相等语义，按对象身份比较。
                return a.base.get() == b.base.get();
            }
        }
        // 判断是否是省略号符号 ...。
        bool is_ellipsis(const Datum& datum)
        {
            return is_symbol(datum) && symbol_name(datum) == "...";
        }

        struct Capture;
        using CapturePtr = std::shared_ptr<Capture>;

        struct Capture {
            bool repeated = false;
            std::optional<Datum> datum;
            std::vector<CapturePtr> items;
            explicit Capture(const Datum& value) 
                : repeated(false), datum(value) {}
            explicit Capture(std::vector<CapturePtr> values)
                : repeated(true), items(std::move(values)) {}
        };

        bool capture_equal(const CapturePtr& a,const CapturePtr& b){
            if(!a || !b){
                return a == b;
            }
            if(a->repeated != b->repeated){
                return false;
            }
            if(!a->repeated){
                return datum_equal(*a->datum,*b->datum);
            }
            if(a->items.size() != b->items.size()){
                return false;
            }
            for(std::size_t i=0;i<a->items.size();i++){
                if(!capture_equal(a->items[i],b->items[i])) return false;
            }
            return true;
        }

        using MatchEnv = std::unordered_map<std::string, CapturePtr>;
        // 把一次捕获写入环境；如果同名变量已经捕获过，就要求内容相等。
        bool bind_capture(MatchEnv& env, const std::string& name, const CapturePtr& capture)
        {
            const auto found = env.find(name);
            if (found == env.end()) {
                env.emplace(name, capture);
                return true;
            }
            // pattern 中同一个变量出现多次时，必须捕获到相同的语法片段。
            return capture_equal(found->second, capture);
        }
        // 收集一个 pattern 中所有“模式变量”的名字。
        //
        // 以下符号不是模式变量：
        //   - _       通配符
        //   - ...     省略号标记
        //   - literals 中的标识符（包括宏名本身）
        void collect_pattern_variables(const Datum& pattern,
        const std::unordered_set<std::string>& literals,
        std::unordered_set<std::string>& result){
            if(is_symbol(pattern)){
                const std::string name = symbol_name(pattern);
                if(literals.count(name) || name == "..." || name == "_") return;
                result.insert(name);
                return;
            }
            if(is_pair(pattern)){
                const auto parts = split_list(pattern);
                for(const Datum& element : parts.first){
                    collect_pattern_variables(element,literals,result);
                }
                collect_pattern_variables(parts.second,literals,result);
            }
        }

        bool match_pattern(
            const Datum& pattern,
            const Datum& input,
            const std::unordered_set<std::string>& literals,
            MatchEnv& env)
        {
            // 1. 符号
            if (is_symbol(pattern)) {
                const std::string name = symbol_name(pattern);
                if (name == "_") {
                    return true;
                }
                if (name == "...") {
                    return false;
                }
                if (literals.count(name) != 0) {
                    // literal 标识符：按符号名匹配，不捕获。
                    return is_symbol(input) && symbol_name(input) == name;
                }
                return bind_capture(
                    env, name, std::make_shared<Capture>(input));
            }
            // 2. 空表
            if (is_nil(pattern)) {
                return is_nil(input);
            }
            // 3. 其他原子（数字、布尔、字符串、字符等）
            if (!is_pair(pattern)) {
                return datum_equal(pattern, input);
            }
            // 4. Pair pattern：input 必须是 Pair 或空表。
            //    例如 (x ...) 可以匹配空表。
            if (!is_pair(input) && !is_nil(input)) {
                return false;
            }
            const auto pattern_parts = split_list(pattern);
            const auto input_parts = split_list(input);
            const auto& pattern_elements = pattern_parts.first;
            const Datum& pattern_tail = pattern_parts.second;
            const auto& input_elements = input_parts.first;
            const Datum& input_tail = input_parts.second;
            // 查找本层的 ...
            std::size_t ellipsis_position = 0;
            std::size_t ellipsis_count = 0;
            for (std::size_t i = 0; i < pattern_elements.size(); ++i) {
                if (is_ellipsis(pattern_elements[i])) {
                    ellipsis_position = i;
                    ++ellipsis_count;
                }
            }
            if (ellipsis_count > 1) {
                return false;
            }
            // 4.1 没有 ...
            if (ellipsis_count == 0) {
                if (pattern_elements.size() > input_elements.size()) {
                    return false;
                }
                for (std::size_t i = 0; i < pattern_elements.size(); ++i) {
                    if (!match_pattern(pattern_elements[i], input_elements[i],
                                       literals, env)) {
                        return false;
                    }
                }
                // pattern_tail 要匹配“消耗掉 pattern_elements.size() 个 Pair 后
                // 剩下的 cdr”。例如 pattern (x . y) 搭配 input (1 2)：
                // 消耗掉 car=1 后，remainder 是 (2)，y 捕获 (2)。
                Datum remainder = input;
                for (std::size_t i = 0; i < pattern_elements.size(); ++i) {
                    remainder = pair_cell(remainder).second;
                }
                return match_pattern(pattern_tail, remainder, literals, env);
            }
            // 4.2 有 ...
            if (ellipsis_position == 0) {
                return false;
            }
            const Datum& repeated_pattern = pattern_elements[ellipsis_position - 1];
            const std::size_t prefix_count = ellipsis_position - 1;
            const std::size_t suffix_count =
                pattern_elements.size() - ellipsis_position - 1;
            if (input_elements.size() < prefix_count + suffix_count) {
                return false;
            }
            // 前缀按顺序匹配
            for (std::size_t i = 0; i < prefix_count; ++i) {
                if (!match_pattern(pattern_elements[i], input_elements[i],
                                   literals, env)) {
                    return false;
                }
            }
            // 后缀匹配输入最后的 suffix_count 个元素
            for (std::size_t j = 0; j < suffix_count; ++j) {
                const std::size_t input_index =
                    input_elements.size() - suffix_count + j;
                if (!match_pattern(pattern_elements[ellipsis_position + 1 + j],
                                   input_elements[input_index], literals, env)) {
                    return false;
                }
            }
            // 中间部分交给 repeated_pattern
            const std::size_t middle_begin = prefix_count;
            const std::size_t middle_end = input_elements.size() - suffix_count;
            std::vector<MatchEnv> local_envs;
            for (std::size_t i = middle_begin; i < middle_end; ++i) {
                MatchEnv local;
                if (!match_pattern(repeated_pattern, input_elements[i],
                                   literals, local)) {
                    return false;
                }
                local_envs.push_back(std::move(local));
            }
            // 把每个重复元素的捕获包装成一层列表。
            std::unordered_set<std::string> repeated_variables;
            collect_pattern_variables(repeated_pattern, literals, repeated_variables);
            if (local_envs.empty()) {
                // 零次匹配：仍然要给变量建立“空列表”的捕获，
                // 否则模板里的 (x ...) 无法知道 x 的重复长度是 0。
                for (const std::string& name : repeated_variables) {
                    if (!bind_capture(
                            env, name,
                            std::make_shared<Capture>(std::vector<CapturePtr>{}))) {
                        return false;
                    }
                }
            } else {
                for (const std::string& name : repeated_variables) {
                    std::vector<CapturePtr> items;
                    items.reserve(local_envs.size());
                    for (const MatchEnv& local : local_envs) {
                        const auto found = local.find(name);
                        if (found == local.end()) {
                            return false;
                        }
                        items.push_back(found->second);
                    }
                    if (!bind_capture(
                            env, name,
                            std::make_shared<Capture>(std::move(items)))) {
                        return false;
                    }
                }
            }
            // 后缀/前缀消耗完后，pattern_tail 匹配输入的最终 cdr。
            return match_pattern(pattern_tail, input_tail, literals, env);
        }

        struct SyntaxRule {
            Datum pattern;
            Datum templ;
            std::unordered_set<std::string> pattern_variables;
            // Datum 没有默认构造函数，这里给 rule 一个占位初值，
            // 方便在 parse_macro_definition 中先创建再赋值。
            SyntaxRule()
                : pattern(NilAccessor::nil_datum()),
                  templ(NilAccessor::nil_datum()) {}
        };
        struct Macro {
            std::string name;
            std::unordered_set<std::string> literals;
            std::vector<SyntaxRule> rules;
        };
        struct State {
            std::unordered_map<std::string, Macro> macros;
            std::unordered_map<std::string, std::string> aliases;
            //内部名->原名
            std::size_t next_id = 0;
            bool definition_section = true;
        };
        struct HygieneState {
            std::unordered_map<std::string, std::string> renames;
            //原名->内部名
        };

        bool is_syntax_keyword(const std::string& name)
        {
            static const std::unordered_set<std::string> keywords = {
                "quote", "if", "begin", "define", "set!", "lambda",
                "let", "letrec", "cond", "and", "or",
                "define-syntax", "syntax-rules", "else", "=>"
            };
            return keywords.count(name) != 0;
        }

        std::string fresh_name(State& state, const std::string& tag)
        {
            return "__expander_" + tag + "_" + std::to_string(state.next_id++);
        }

        std::string rename_introduced(
            State& state,
            const std::string& name,
            HygieneState& hygiene)
        {
            if (name == "_" || name == "..."
                || is_syntax_keyword(name)
                || state.macros.count(name) != 0) {
                return name;
            }
            const auto found = hygiene.renames.find(name);
            if (found != hygiene.renames.end()) {
                return found->second;
            }
            const std::string generated = fresh_name(state, "macro");
            hygiene.renames.emplace(name, generated);
            state.aliases[generated] = name;
            return generated;
        }

        using TemplateContext = std::unordered_map<std::string, CapturePtr>;
        // 收集模板中出现的 pattern 变量。
        // 用于：
        //   1. 判断 ... 重复次数由哪些变量提供；
        //   2. 确认模板里没有使用当前深度不存在的变量。
        void collect_template_variables(
            const Datum& templ,
            const std::unordered_set<std::string>& pattern_variables,
            std::unordered_set<std::string>& result)
        {
            if (is_symbol(templ)) {
                const std::string name = symbol_name(templ);
                if (pattern_variables.count(name) != 0) {
                    result.insert(name);
                }
                return;
            }
            if (is_pair(templ)) {
                const auto parts = split_list(templ);
                for (const Datum& element : parts.first) {
                    collect_template_variables(element, pattern_variables, result);
                }
                collect_template_variables(parts.second, pattern_variables, result);
            }
        }

        Datum expand_template(
            const Datum& templ,
            const TemplateContext& context,
            const Macro& macro,
            const SyntaxRule& rule,
            State& state,
            HygieneState& hygiene,
            bool hygienic);

                // 展开 template 中带 ... 的重复片段，例如：
        //   (list item ...)
        //  Repeated template 是 item，收集出 item 的 Capture 列表，逐个展开。
        void expand_repeated_template(
            const Datum& repeated_template,
            const TemplateContext& context,
            const Macro& macro,
            const SyntaxRule& rule,
            State& state,
            HygieneState& hygiene,
            bool hygienic,
            std::vector<Datum>& output)
        {
            std::unordered_set<std::string> variables;
            collect_template_variables(repeated_template, rule.pattern_variables, variables);
            bool found_repeated = false;
            std::size_t repeat_count = 0;
            for (const std::string& name : variables) {
                const auto found = context.find(name);
                if (found == context.end()) {
                    fail("pattern variable has no match in template: " + name);
                }
                if (found->second->repeated) {
                    if (!found_repeated) {
                        repeat_count = found->second->items.size();
                        found_repeated = true;
                    } else if (repeat_count != found->second->items.size()) {
                        fail("pattern variables have different ellipsis lengths");
                    }
                }
            }
            if (!found_repeated) {
                fail("ellipsis in template has no repeated pattern variable");
            }
            for (std::size_t index = 0; index < repeat_count; ++index) {
                TemplateContext child = context;
                for (const std::string& name : variables) {
                    const auto found = context.find(name);
                    if (found != context.end() && found->second->repeated) {
                        if (index >= found->second->items.size()) {
                            fail("ellipsis index out of range");
                        }
                        child[name] = found->second->items[index];
                    }
                }
                output.push_back(expand_template(
                    repeated_template, child, macro, rule,
                    state, hygiene, hygienic));
            }
        }
        Datum expand_template(
            const Datum& templ,
            const TemplateContext& context,
            const Macro& macro,
            const SyntaxRule& rule,
            State& state,
            HygieneState& hygiene,
            bool hygienic)
        {
            // 1. 符号：可能是 pattern 变量，也可能是模板引入的标识符。
            if (is_symbol(templ)) {
                const std::string name = symbol_name(templ);
                if (rule.pattern_variables.count(name) != 0) {
                    const auto found = context.find(name);
                    if (found == context.end()) {
                        fail("pattern variable has no match: " + name);
                    }
                    if (found->second->repeated) {
                        fail("pattern variable used without ellipsis: " + name);
                    }
                    return *found->second->datum;
                }
                if (!hygienic) {
                    // quote 内部：只替换 pattern 变量，不改写引入的标识符。
                    return make_symbol(name);
                }
                return make_symbol(rename_introduced(state, name, hygiene));
            }
            // 2. 非 Pair 原子
            if (!is_pair(templ)) {
                return templ;
            }
            const auto parts = split_list(templ);
            const auto& elements = parts.first;
            const Datum& tail = parts.second;
            // 3. (quote datum)：datum 里的普通符号不应该被卫生性重命名，
            //    但 pattern 变量仍要被替换。例如 head-tail 宏中的
            //    (quote (x . y)) 要变成 (quote (a . b))。
            if (elements.size() == 2 && is_nil(tail)
                && is_symbol(elements[0])
                && symbol_name(elements[0]) == "quote"
                && rule.pattern_variables.count("quote") == 0) {
                const Datum expanded_inner = expand_template(
                    elements[1], context, macro, rule,
                    state, hygiene, false);
                return make_list({make_symbol("quote"), expanded_inner});
            }
            // 4. 普通模板列表：逐个元素展开，遇到 ... 则重复前一个子模板。
            std::vector<Datum> expanded_elements;
            for (std::size_t i = 0; i < elements.size();) {
                if (is_ellipsis(elements[i])) {
                    fail("ellipsis has no preceding template");
                }
                if (i + 1 < elements.size() && is_ellipsis(elements[i + 1])) {
                    expand_repeated_template(
                        elements[i], context, macro, rule,
                        state, hygiene, hygienic, expanded_elements);
                    i += 2;
                } else {
                    expanded_elements.push_back(expand_template(
                        elements[i], context, macro, rule,
                        state, hygiene, hygienic));
                    ++i;
                }
            }
            const Datum expanded_tail = expand_template(
                tail, context, macro, rule, state, hygiene, hygienic);
            return make_list(expanded_elements, expanded_tail);
        }

        Datum expand_macro(
            State& state,
            const Macro& macro,
            const Datum& form)
        {
            for (const SyntaxRule& rule : macro.rules) {
                MatchEnv captures;
                if (match_pattern(rule.pattern, form, macro.literals, captures)) {
                    HygieneState hygiene;
                    return expand_template(
                        rule.templ, captures, macro, rule, state, hygiene, true);
                }
            }
            fail("no matching syntax-rules pattern for macro: " + macro.name);
        }

        // 检查 pattern 中的 ... 是否出现在合法位置：
        //   - 不能在一层列表的开头；
        //   - 同一层列表最多一个 ...；
        //   - 不能直接出现在 dotted tail 中。
        void validate_pattern(
            const Datum& pattern,
            const std::unordered_set<std::string>& literals)
        {
            if (is_symbol(pattern)) {
                if (symbol_name(pattern) == "...") {
                    fail("misplaced ellipsis in pattern");
                }
                return;
            }
            if (!is_pair(pattern)) {
                return;
            }
            const auto parts = split_list(pattern);
            std::size_t ellipsis_count = 0;
            for (std::size_t i = 0; i < parts.first.size(); ++i) {
                if (is_ellipsis(parts.first[i])) {
                    if (i == 0) {
                        fail("ellipsis at the beginning of a pattern list");
                    }
                    ++ellipsis_count;
                }
            }
            if (ellipsis_count > 1) {
                fail("multiple ellipses in one pattern list");
            }
            for (const Datum& element : parts.first) {
                if (!is_ellipsis(element)) {
                    validate_pattern(element, literals);
                }
            }
            if (is_symbol(parts.second) && symbol_name(parts.second) == "...") {
                fail("ellipsis in dotted pattern tail");
            }
            validate_pattern(parts.second, literals);
        }

                Macro parse_macro_definition(const Datum& form)
        {
            const auto form_parts = split_list(form);
            if (!is_nil(form_parts.second) || form_parts.first.size() != 3) {
                fail("define-syntax expects a name and one syntax-rules form");
            }
            if (!is_symbol(form_parts.first[1])) {
                fail("define-syntax name must be a symbol");
            }
            const std::string name = symbol_name(form_parts.first[1]);
            if (name == "_" || name == "..." || is_syntax_keyword(name)) {
                fail("invalid macro name: " + name);
            }
            const auto syntax_parts = split_list(form_parts.first[2]);
            if (!is_nil(syntax_parts.second)
                || syntax_parts.first.size() < 2
                || !is_symbol(syntax_parts.first[0])
                || symbol_name(syntax_parts.first[0]) != "syntax-rules") {
                fail("define-syntax body must be a syntax-rules form");
            }
            Macro macro;
            macro.name = name;
            macro.literals.insert(name);
            const auto literal_parts = split_list(syntax_parts.first[1]);
            if (!is_nil(literal_parts.second)) {
                fail("syntax-rules literal list must be a proper list");
            }
            for (const Datum& literal : literal_parts.first) {
                if (!is_symbol(literal)) {
                    fail("syntax-rules literal must be a symbol");
                }
                const std::string literal_name = symbol_name(literal);
                if (literal_name == "...") {
                    fail("... cannot be a syntax-rules literal");
                }
                macro.literals.insert(literal_name);
            }
            if (syntax_parts.first.size() < 3) {
                fail("syntax-rules needs at least one rule");
            }
            for (std::size_t i = 2; i < syntax_parts.first.size(); ++i) {
                const auto rule_parts = split_list(syntax_parts.first[i]);
                if (!is_nil(rule_parts.second) || rule_parts.first.size() != 2) {
                    fail("syntax-rules rule must be (pattern template)");
                }
                if (!is_pair(rule_parts.first[0])) {
                    fail("syntax-rules pattern must be a list");
                }
                const auto pattern_parts = split_list(rule_parts.first[0]);
                if (pattern_parts.first.empty()
                    || !is_symbol(pattern_parts.first[0])) {
                    fail("macro pattern must start with a symbol");
                }
                const std::string pattern_head = symbol_name(pattern_parts.first[0]);
                if (pattern_head != "_" && pattern_head != name) {
                    fail("macro pattern must start with the macro name or _");
                }
                validate_pattern(rule_parts.first[0], macro.literals);
                SyntaxRule rule;
                rule.pattern = rule_parts.first[0];
                rule.templ = rule_parts.first[1];
                collect_pattern_variables(
                    rule.pattern, macro.literals, rule.pattern_variables);
                macro.rules.push_back(std::move(rule));
            }
            return macro;
        }

        Datum expand_let(const Datum& form)
        {
            const auto form_parts = split_list(form);
            if (!is_nil(form_parts.second) || form_parts.first.size() < 3) {
                fail("let expects bindings and at least one body expression");
            }
            const auto binding_parts = split_list(form_parts.first[1]);
            if (!is_nil(binding_parts.second)) {
                fail("let bindings must be a proper list");
            }
            std::vector<Datum> parameters;
            std::vector<Datum> initializers;
            for (const Datum& binding : binding_parts.first) {
                const auto pair_parts = split_list(binding);
                if (!is_nil(pair_parts.second) || pair_parts.first.size() != 2) {
                    fail("each let binding must be (name expression)");
                }
                if (!is_symbol(pair_parts.first[0])) {
                    fail("let binding name must be a symbol");
                }
                parameters.push_back(pair_parts.first[0]);
                initializers.push_back(pair_parts.first[1]);
            }
            const Datum formals = make_list(parameters);
            std::vector<Datum> lambda_elements;
            lambda_elements.push_back(make_symbol("lambda"));
            lambda_elements.push_back(formals);
            for (std::size_t i = 2; i < form_parts.first.size(); ++i) {
                lambda_elements.push_back(form_parts.first[i]);
            }
            const Datum lambda = make_list(lambda_elements);
            std::vector<Datum> application_elements;
            application_elements.push_back(lambda);
            for (const Datum& initializer : initializers) {
                application_elements.push_back(initializer);
            }
            return make_list(application_elements);
        }

        // letrec:
        //   (letrec ((x e1) (y e2)) body ...)
        // =>
        //   (let ((x #f) (y #f)) (set! x e1) (set! y e2) body ...)
        Datum expand_letrec(const Datum& form)
        {
            const auto form_parts = split_list(form);
            if (!is_nil(form_parts.second) || form_parts.first.size() < 3) {
                fail("letrec expects bindings and at least one body expression");
            }
            const auto binding_parts = split_list(form_parts.first[1]);
            if (!is_nil(binding_parts.second)) {
                fail("letrec bindings must be a proper list");
            }
            std::vector<Datum> let_bindings;
            std::vector<Datum> assignments;
            for (const Datum& binding : binding_parts.first) {
                const auto pair_parts = split_list(binding);
                if (!is_nil(pair_parts.second) || pair_parts.first.size() != 2) {
                    fail("each letrec binding must be (name expression)");
                }
                if (!is_symbol(pair_parts.first[0])) {
                    fail("letrec binding name must be a symbol");
                }
                const Datum name = pair_parts.first[0];
                let_bindings.push_back(make_list({name, make_boolean(false)}));
                assignments.push_back(make_list({
                    make_symbol("set!"), name, pair_parts.first[1]
                }));
            }
            std::vector<Datum> output;
            output.push_back(make_symbol("let"));
            output.push_back(make_list(let_bindings));
            for (const Datum& assignment : assignments) {
                output.push_back(assignment);
            }
            for (std::size_t i = 2; i < form_parts.first.size(); ++i) {
                output.push_back(form_parts.first[i]);
            }
            return make_list(output);
        }
                // cond:
        //   (cond)                           => (if #f #f)
        //   (cond (else e ...))              => (begin e ...)
        //   (cond (test e ...) rest ...)     => (if test (begin e ...) (cond rest ...))
        //   (cond (test) rest ...)           => (let ((tmp test)) (if tmp tmp (cond rest ...)))
        //   (cond (test => proc) rest ...)   => (let ((tmp test)) (if tmp (proc tmp) (cond rest ...)))
        Datum expand_cond(State& state, const Datum& form)
        {
            const auto form_parts = split_list(form);
            if (!is_nil(form_parts.second)) {
                fail("cond must be a proper list");
            }
            if (form_parts.first.size() == 1) {
                return make_list({make_symbol("if"), make_boolean(false),
                                  make_boolean(false)});
            }
            const auto& first_clause_datum = form_parts.first[1];
            const auto clause_parts = split_list(first_clause_datum);
            if (!is_nil(clause_parts.second) || clause_parts.first.empty()) {
                fail("cond clause must be a non-empty proper list");
            }
            const auto& clause = clause_parts.first;
            const bool is_else = is_symbol(clause[0]) && symbol_name(clause[0]) == "else";
            if (is_else) {
                if (form_parts.first.size() != 2) {
                    fail("else must be the last cond clause");
                }
                if (clause.size() < 2) {
                    fail("else clause needs at least one result expression");
                }
                std::vector<Datum> begin_elements;
                begin_elements.push_back(make_symbol("begin"));
                for (std::size_t i = 1; i < clause.size(); ++i) {
                    begin_elements.push_back(clause[i]);
                }
                return make_list(begin_elements);
            }
            // 构造剩余 cond 的文本；外层 expand_datum 会继续展开它。
            std::vector<Datum> remaining_clauses;
            for (std::size_t i = 2; i < form_parts.first.size(); ++i) {
                remaining_clauses.push_back(form_parts.first[i]);
            }
            std::vector<Datum> next_cond_elements;
            next_cond_elements.push_back(make_symbol("cond"));
            for (const Datum& clause : remaining_clauses) {
                next_cond_elements.push_back(clause);
            }
            const Datum next_cond = make_list(next_cond_elements);
            // clause 的第一项是 test；第二项是 => 时做特殊处理。
            const bool is_arrow = clause.size() >= 2
                && is_symbol(clause[1]) && symbol_name(clause[1]) == "=>";
            if (is_arrow) {
                if (clause.size() != 3) {
                    fail("=> clause must have exactly one receiver expression");
                }
                const Datum tmp = make_symbol(fresh_name(state, "cond_tmp"));
                // (let ((tmp test)) (if tmp (proc tmp) next_cond))
                return make_list({
                    make_symbol("let"),
                    make_list({make_list({tmp, clause[0]})}),
                    make_list({
                        make_symbol("if"), tmp,
                        make_list({clause[2], tmp}),
                        next_cond
                    })
                });
            }
            if (clause.size() == 1) {
                // test-only 分支：测试值只求值一次，并且为真时返回测试值。
                const Datum tmp = make_symbol(fresh_name(state, "cond_tmp"));
                return make_list({
                    make_symbol("let"),
                    make_list({make_list({tmp, clause[0]})}),
                    make_list({
                        make_symbol("if"), tmp, tmp, next_cond
                    })
                });
            }
            // 普通分支：包含一个或多个结果表达式。
            std::vector<Datum> result_elements;
            result_elements.push_back(make_symbol("begin"));
            for (std::size_t i = 1; i < clause.size(); ++i) {
                result_elements.push_back(clause[i]);
            }
            const Datum result = make_list(result_elements);
            return make_list({
                make_symbol("if"), clause[0], result, next_cond
            });
        }

                // and:
        //   (and)          => #t
        //   (and e)        => e
        //   (and e1 e ...) => (if e1 (and e ...) #f)
        Datum expand_and(const Datum& form)
        {
            const auto parts = split_list(form);
            if (!is_nil(parts.second)) {
                fail("and must be a proper list");
            }
            if (parts.first.size() == 1) {
                return make_boolean(true);
            }
            if (parts.first.size() == 2) {
                return parts.first[1];
            }
            std::vector<Datum> rest;
            rest.push_back(make_symbol("and"));
            for (std::size_t i = 2; i < parts.first.size(); ++i) {
                rest.push_back(parts.first[i]);
            }
            return make_list({
                make_symbol("if"), parts.first[1], make_list(rest),
                make_boolean(false)
            });
        }
        // or:
        //   (or)          => #f
        //   (or e)        => e
        //   (or e1 e ...) => (let ((tmp e1)) (if tmp tmp (or e ...)))
        Datum expand_or(State& state, const Datum& form)
        {
            const auto parts = split_list(form);
            if (!is_nil(parts.second)) {
                fail("or must be a proper list");
            }
            if (parts.first.size() == 1) {
                return make_boolean(false);
            }
            if (parts.first.size() == 2) {
                return parts.first[1];
            }
            const Datum tmp = make_symbol(fresh_name(state, "or_tmp"));
            std::vector<Datum> rest;
            rest.push_back(make_symbol("or"));
            for (std::size_t i = 2; i < parts.first.size(); ++i) {
                rest.push_back(parts.first[i]);
            }
            return make_list({
                make_symbol("let"),
                make_list({make_list({tmp, parts.first[1]})}),
                make_list({make_symbol("if"), tmp, tmp, make_list(rest)})
            });
        }
        Datum expand_datum(State& state, const Datum& datum, std::size_t depth);
        // 对普通调用/未知形式：展开 operator 和所有操作数，保留原列表结构。
        // 普通过程调用：operator 和所有操作数都要继续展开。
        // 例如 ((lambda (x) (let (...) ...)) (foo)) 里的 lambda body 和参数
        // 都可能包含宏或派生形式。
        Datum expand_application(
            State& state,
            const std::vector<Datum>& elements,
            const Datum& tail,
            std::size_t depth)
        {
            std::vector<Datum> expanded;
            expanded.reserve(elements.size());
            for (const Datum& element : elements) {
                expanded.push_back(expand_datum(state, element, depth));
            }
            return make_list(expanded, tail);
        }

        // 展开一个 datum：
        //   1. 先检查用户宏；
        //   2. 再处理 quote / 派生形式 / 核心形式；
        //   3. 最后按普通调用递归处理。
        // 返回值仍然是 Datum，Analyzer 只看到核心语法。
                Datum expand_datum(State& state, const Datum& datum, std::size_t depth)
        {
            static constexpr std::size_t kMaxDepth = 10000;
            if (depth > kMaxDepth) {
                fail("expansion nesting is too deep");
            }
            if (!is_pair(datum)) {
                return datum;
            }
            const auto parts = split_list(datum);
            if (parts.first.empty()) {
                return datum;
            }
            // 表头不是符号：这是 ((lambda ...) ...)、(f ...) 等调用，
            // 直接展开所有子表达式。
            if (!is_symbol(parts.first[0])) {
                return expand_application(state, parts.first, parts.second, depth);
            }
            const std::string head = symbol_name(parts.first[0]);
            // 1. 宏优先：用户自定义宏
            const auto macro_found = state.macros.find(head);
            if (macro_found != state.macros.end()) {
                const Datum expanded = expand_macro(state, macro_found->second, datum);
                return expand_datum(state, expanded, depth + 1);
            }
            // 2. 嵌套的 define-syntax 不允许：宏定义必须在顶层定义区。
            if (head == "define-syntax") {
                fail("define-syntax is only allowed in the top-level definition section");
            }
            // 3. quote：内部是数据，不继续展开。
            if (head == "quote") {
                return datum;
            }
            // 4. 派生形式
            if (head == "let") {
                return expand_datum(state, expand_let(datum), depth + 1);
            }
            if (head == "letrec") {
                return expand_datum(state, expand_letrec(datum), depth + 1);
            }
            if (head == "cond") {
                return expand_datum(state, expand_cond(state, datum), depth + 1);
            }
            if (head == "and") {
                return expand_datum(state, expand_and(datum), depth + 1);
            }
            if (head == "or") {
                return expand_datum(state, expand_or(state, datum), depth + 1);
            }
            // 5. 核心形式：展开其中的子表达式，但保留核心形式本身。
            //    形状不合法时直接返回原 datum，让 Analyzer 报更具体的错误。
            if (head == "if" && is_nil(parts.second)
                && (parts.first.size() == 3 || parts.first.size() == 4)) {
                std::vector<Datum> expanded;
                expanded.push_back(parts.first[0]);
                for (std::size_t i = 1; i < parts.first.size(); ++i) {
                    expanded.push_back(expand_datum(state, parts.first[i], depth));
                }
                return make_list(expanded);
            }
            if (head == "begin" && is_nil(parts.second) && parts.first.size() >= 2) {
                std::vector<Datum> expanded;
                expanded.push_back(parts.first[0]);
                for (std::size_t i = 1; i < parts.first.size(); ++i) {
                    expanded.push_back(expand_datum(state, parts.first[i], depth));
                }
                return make_list(expanded);
            }
            if (head == "lambda" && is_nil(parts.second) && parts.first.size() >= 3) {
                std::vector<Datum> expanded;
                expanded.push_back(parts.first[0]);
                expanded.push_back(parts.first[1]); // formals 不展开
                for (std::size_t i = 2; i < parts.first.size(); ++i) {
                    expanded.push_back(expand_datum(state, parts.first[i], depth));
                }
                return make_list(expanded);
            }
            if (head == "define" && is_nil(parts.second) && parts.first.size() >= 3) {
                std::vector<Datum> expanded;
                expanded.push_back(parts.first[0]);
                expanded.push_back(parts.first[1]); // define 的名字/函数头不展开
                if (is_symbol(parts.first[1]) && parts.first.size() == 3) {
                    expanded.push_back(expand_datum(state, parts.first[2], depth));
                } else if (is_pair(parts.first[1])) {
                    for (std::size_t i = 2; i < parts.first.size(); ++i) {
                        expanded.push_back(expand_datum(state, parts.first[i], depth));
                    }
                } else {
                    return datum;
                }
                return make_list(expanded);
            }
            if (head == "set!" && is_nil(parts.second) && parts.first.size() == 3) {
                return make_list({
                    parts.first[0],
                    parts.first[1],
                    expand_datum(state, parts.first[2], depth)
                });
            }
            // 6. 其他情况：普通调用
            return expand_application(state, parts.first, parts.second, depth);
        }
                // 顶层入口：
        //   - 顶层 define-syntax：注册宏，返回 nullopt（不产生表达式）；
        //   - 其他 datum：标记定义区结束，再递归展开。
        // 返回 nullopt 的调用方（main/oj_main）会跳过分析、求值和打印。
        std::optional<Datum> expand_top_level_impl(State& state, const Datum& datum)
        {
            // 顶层 define-syntax 会注册宏并返回 nullopt（不产生运行时表达式）。
            if (is_pair(datum)) {
                const auto parts = split_list(datum);
                if (!parts.first.empty()
                    && is_symbol(parts.first[0])
                    && symbol_name(parts.first[0]) == "define-syntax") {
                    if (!state.definition_section) {
                        fail("define-syntax is only allowed before the first expression");
                    }
                    Macro macro = parse_macro_definition(datum);
                    const std::string macro_name = macro.name;
                    state.macros[macro_name] = std::move(macro);
                    return std::nullopt;
                }
                // R5RS 的顶层 begin 可以拼接定义区。这里允许
                //   (begin (define-syntax ...) (define-syntax ...) expr ...)
                // 这种写法：在第一个普通表达式之前，其中的 define-syntax
                // 仍然属于顶层定义区；宏定义本身不进入输出。
                if (!parts.first.empty()
                    && is_symbol(parts.first[0])
                    && symbol_name(parts.first[0]) == "begin"
                    && is_nil(parts.second)
                    && parts.first.size() >= 2
                    && state.definition_section) {
                    std::vector<Datum> ordinary;
                    bool saw_macro = false;
                    for (std::size_t i = 1; i < parts.first.size(); ++i) {
                        const Datum& element = parts.first[i];
                        bool is_macro_definition = false;
                        if (is_pair(element)) {
                            const auto element_parts = split_list(element);
                            if (!element_parts.first.empty()
                                && is_symbol(element_parts.first[0])
                                && symbol_name(element_parts.first[0]) == "define-syntax") {
                                is_macro_definition = true;
                            }
                        }
                        if (is_macro_definition) {
                            if (!state.definition_section) {
                                fail("define-syntax is only allowed before the first expression");
                            }
                            Macro macro = parse_macro_definition(element);
                            const std::string macro_name = macro.name;
                            state.macros[macro_name] = std::move(macro);
                            saw_macro = true;
                            continue;
                        }
                        state.definition_section = false;
                        ordinary.push_back(expand_datum(state, element, 0));
                    }
                    if (ordinary.empty()) {
                        // 全是宏定义：没有运行时表达式可分析。
                        if (saw_macro) {
                            return std::nullopt;
                        }
                        // (begin) 本身不合法，交给 Analyzer 报错。
                        return datum;
                    }
                    if (ordinary.size() == 1) {
                        return ordinary[0];
                    }
                    std::vector<Datum> rebuilt;
                    rebuilt.push_back(make_symbol("begin"));
                    for (const Datum& expression : ordinary) {
                        rebuilt.push_back(expression);
                    }
                    return make_list(rebuilt);
                }
            }
            // 从这里开始就是普通顶层表达式；之后禁止 define-syntax。
            state.definition_section = false;
            return expand_datum(state, datum, 0);
        }
    }

    struct Expander::Impl {
        // TODO Expander: design persistent macro, definition-section and hygiene state.
        State state;
    };

    Expander::Expander() : impl_(std::make_unique<Impl>()) {}
    Expander::~Expander() = default;
    Expander::Expander(Expander&&) noexcept = default;
    Expander& Expander::operator=(Expander&&) noexcept = default;

    std::optional<Datum_Utility::Datum>
    Expander::expand_top_level(const Datum_Utility::Datum& datum)
    {
        return expand_top_level_impl(impl_->state, datum);
    }

    void Expander::register_aliases(Frame::CompileEnv& compile_environment) const
    {
        // 把宏卫生性生成的全部“内部名 -> 原名”交给 Analyzer。
        // CompileEnv::add_alias 自己会找到根环境并保存别名。
        for (const auto& entry : impl_->state.aliases) {
            compile_environment.add_alias(entry.first, entry.second);
        }
    }
}