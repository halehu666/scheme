
#include "Evaluator.h"
#include "Analyzer.h"
#include "Exception.h"
#include <climits>
#include <cstddef>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace Evaluator {
    namespace{
        using namespace Datum_Utility;
        using namespace Frame;

        Datum make_void(){
            return Datum(new VoidDatum());
        }

        bool is_false(const Datum& datum){
            if (datum.getType() != Datum_Type::D_Boolean) {
                return false;
            }
            return !std::static_pointer_cast<BooleanDatum>(datum.base)->value;
        }

        bool is_number(const Datum& datum){
            return datum.getType() == Datum_Type::D_Integer
                || datum.getType() == Datum_Type::D_Rational;
        }
        bool is_pair(const Datum& datum){
            return datum.getType() == Datum_Type::D_Pair;
        }

        [[noreturn]] void arity_error(const std::string& name,const std::string& expected){
            throw SchemeException::Evaluator_Error(name + " expects " + expected);
        }

        [[noreturn]] void type_error(const std::string& name,const std::string& expected)
        {
            throw SchemeException::Unexpected_Type(
                name + " expects " + expected);
        }
        //要求数量正确
        void require_exact(const std::string& name,const std::vector<Datum>& arguments,std::size_t count){
            if (arguments.size() != count) {
                arity_error(name, std::to_string(count) + " argument(s)");
            }
        }

        void require_at_least(const std::string& name,const std::vector<Datum>& arguments,std::size_t count){
            if (arguments.size() < count) {
                arity_error(name, "at least " + std::to_string(count) + " argument(s)");
            }
        }

        std::pair<Datum,Datum> pair_cell(const Datum& datum){
            return std::static_pointer_cast<PairDatum>(datum.base) -> value;
        }

        // 把 vector 变成 Scheme proper list：(1 2 3) = Pair(1, Pair(2, Pair(3, nil)))
        Datum vector_to_list(const std::vector<Datum>& items){
            Datum res = NilAccessor::nil_datum();
            for(auto it = items.rbegin();it != items.rend();it++){
                res = Datum(new PairDatum(std::make_pair(*it,res)));
            }
            return res;
        }

        struct Rational {
            long long num;
            long long den;
        };

        long long gcd_abs(long long a, long long b){
            if (a < 0) a = -a;
            if (b < 0) b = -b;
            while (b != 0) {
                const long long remainder = a % b;
                a = b;
                b = remainder;
            }
            return a == 0 ? 1 : a;
        }

        Rational normalize(Rational value){
            if (value.den == 0) {
                throw SchemeException::Evaluator_Error("division by zero");
            }
            if (value.den < 0) {
                value.num = -value.num;
                value.den = -value.den;
            }
            const long long divisor = gcd_abs(value.num, value.den);
            value.num /= divisor;
            value.den /= divisor;
            return value;
        }

        Rational to_rational(const Datum& datum){
            if(datum.getType() == Datum_Type::D_Integer){
                const int val = std::static_pointer_cast<IntegerDatum>(datum.base)->value;
                return {static_cast<long long>(val),1};
            }
            if(datum.getType() == Datum_Type::D_Rational){
                const std::pair<int,int> val = std::static_pointer_cast<RationalNumberDatum>(datum.base)->value;
                return normalize({static_cast<long long>(val.first),
                    static_cast<long long>(val.second)});
            }
            type_error("arithmetic", "a number");
        }

        Datum from_rational(Rational val){
            val = normalize(val);
            if(val.num > INT_MAX || val.num < INT_MIN || val.den > INT_MAX){
                throw SchemeException::Evaluator_Error("integer overflow");
            }
            if(val.den == 1){
                return Datum(new IntegerDatum(static_cast<int>(val.num)));
            }
            return Datum(new RationalNumberDatum(std::make_pair(
                static_cast<int>(val.num),static_cast<int>(val.den)
            )));
        }

        Rational rational_add(Rational a,Rational b){
            return normalize({a.num * b.den + b.num * a.den,a.den * b.den});
        }

        Rational rational_sub(Rational a, Rational b){
            return normalize({a.num * b.den - b.num * a.den, a.den * b.den});
        }

        Rational rational_mul(Rational a, Rational b){
            return normalize({a.num * b.num, a.den * b.den});
        }

        Rational rational_div(Rational a, Rational b){
            if (b.num == 0) {
                throw SchemeException::Evaluator_Error("division by zero");
            }
            return normalize({a.num * b.den, a.den * b.num});
        }

        Rational rational_neg(Rational a)
        {
            return normalize({-a.num, a.den});
        }

        int compare_numbers(const Datum& a,const Datum& b){
            const Rational x = to_rational(a);
            const Rational y = to_rational(b);
            const long long l = x.num * y.den;
            const long long r = y.num * x.den;
            if(l < r) return -1;//a < b
            if(l > r) return 1;
            return 0;
        }
        //(+)表示0
        Datum primitive_add(const std::vector<Datum>& arguments){
            Rational res{0,1};
            for(const Datum& datum: arguments){
                res = rational_add(res,to_rational(datum));
            }
            return from_rational(res);
        }
        //(- 5 1 2)表示5 - 1 - 2,只有(-)不合法
        Datum primitive_sub(const std::vector<Datum>& arguments){
            require_at_least("-", arguments, 1);
            Rational result = to_rational(arguments[0]);
            if (arguments.size() == 1) {
                return from_rational(rational_neg(result));
            }
            for (std::size_t i = 1; i < arguments.size(); ++i) {
                result = rational_sub(result, to_rational(arguments[i]));
            }
            return from_rational(result);
        }
        //(*)表示1
        Datum primitive_mul(const std::vector<Datum>& arguments)
        {
            Rational result{1, 1};
            for (const Datum& argument : arguments) {
                result = rational_mul(result, to_rational(argument));
            }
            return from_rational(result);
        }
        // Scheme 的 /：
        //   (/ 4)       → 1/4
        //   (/ 6 4)     → 3/2
        //   (/ 1 2)     → 1/2
        //   (/ 1/2 1/4) → 2
        //
        // 参数：至少 1 个数字
        // 返回：第一个参数除以后面所有参数；1 个参数时取倒数
        // 错误：0 个参数、除数为 0、参数不是数字
        Datum primitive_div(const std::vector<Datum>& arguments){
            require_at_least("/", arguments, 1);
            Rational result = to_rational(arguments[0]);
            if (arguments.size() == 1) {
                return from_rational(rational_div({1, 1}, result));
            }
            for (std::size_t i = 1; i < arguments.size(); ++i) {
                result = rational_div(result, to_rational(arguments[i]));
            }
            return from_rational(result);
        }
        // 比较原语：=、<、>、<=、>=
        // 都支持 2 个或更多参数，并做链式比较：('='后面至少两个参数)
        //   (= 1 1 1)  → #t
        //   (< 1 2 3)  → #t,要求严格小于
        //   (< 1 3 2)  → #f
        // 参数：至少 2 个数字
        // 返回：#t / #f
        // 错误：参数不足、参数不是数字
        Datum primitive_num_equal(const std::vector<Datum>& arguments){
            require_at_least("=",arguments,2);
            for(std::size_t i=1;i<arguments.size();i++){
                if(compare_numbers(arguments[i-1],arguments[i]) != 0){
                    return Datum(new BooleanDatum(false));
                }
            }
            return Datum(new BooleanDatum(true));
        }
        
        Datum primitive_less(const std::vector<Datum>& arguments){
            require_at_least("<", arguments, 2);
            for (std::size_t i = 1; i < arguments.size(); ++i) {
                if (compare_numbers(arguments[i - 1], arguments[i]) >= 0) {
                    return Datum(new BooleanDatum(false));
                }
            }
            return Datum(new BooleanDatum(true));
        }

        Datum primitive_greater(const std::vector<Datum>& arguments){
            require_at_least(">", arguments, 2);
            for (std::size_t i = 1; i < arguments.size(); ++i) {
                if (compare_numbers(arguments[i - 1], arguments[i]) <= 0) {
                    return Datum(new BooleanDatum(false));
                }
            }
            return Datum(new BooleanDatum(true));
        }

        Datum primitive_less_equal(const std::vector<Datum>& arguments){
            require_at_least("<=", arguments, 2);
            for (std::size_t i = 1; i < arguments.size(); ++i) {
                if (compare_numbers(arguments[i - 1], arguments[i]) > 0) {
                    return Datum(new BooleanDatum(false));
                }
            }
            return Datum(new BooleanDatum(true));
        }

        Datum primitive_greater_equal(const std::vector<Datum>& arguments){
            require_at_least(">=", arguments, 2);
            for (std::size_t i = 1; i < arguments.size(); ++i) {
                if (compare_numbers(arguments[i - 1], arguments[i]) < 0) {
                    return Datum(new BooleanDatum(false));
                }
            }
            return Datum(new BooleanDatum(true));
        }

        Datum primitive_cons(const std::vector<Datum>& arguments){
            require_exact("cons",arguments,2);
            return Datum(new PairDatum(std::make_pair(arguments[0],arguments[1])));
        }

        Datum primitive_car(const std::vector<Datum>& arguments){
            require_exact("car", arguments, 1);
            if (!is_pair(arguments[0])) {
                type_error("car", "a pair");
            }
            return pair_cell(arguments[0]).first;
        }

        Datum primitive_cdr(const std::vector<Datum>& arguments){
            require_exact("cdr", arguments, 1);
            if (!is_pair(arguments[0])) {
                type_error("cdr", "a pair");
            }
            return pair_cell(arguments[0]).second;
        }

        Datum primitive_list(const std::vector<Datum>& arguments){
            return vector_to_list(arguments);
        }

        Datum primitive_pairp(const std::vector<Datum>& arguments){
            require_exact("pair?", arguments, 1);
            return Datum(new BooleanDatum(is_pair(arguments[0])));
        }

        Datum primitive_nullp(const std::vector<Datum>& arguments){
            require_exact("null?", arguments, 1);
            return Datum(new BooleanDatum(arguments[0].getType() == Datum_Type::D_NIL));
        }

        Datum primitive_listp(const std::vector<Datum>& arguments){
            require_exact("list?",arguments,1);
            Datum cur = arguments[0];
            while(is_pair(cur)){
                cur = pair_cell(cur).second;
            }
            return Datum(new BooleanDatum(cur.getType() == Datum_Type::D_NIL));
        }

        Datum primitive_not(const std::vector<Datum>& arguments){
            require_exact("not", arguments, 1);
            return Datum(new BooleanDatum(is_false(arguments[0])));
        }

        Datum primitive_booleanp(const std::vector<Datum>& arguments){
            require_exact("boolean?", arguments, 1);
            return Datum(new BooleanDatum(
                arguments[0].getType() == Datum_Type::D_Boolean));
        }

        Datum primitive_numberp(const std::vector<Datum>& arguments){
            require_exact("number?", arguments, 1);
            return Datum(new BooleanDatum(is_number(arguments[0])));
        }

        Datum primitive_symbolp(const std::vector<Datum>& arguments){
            require_exact("symbol?", arguments, 1);
            return Datum(new BooleanDatum(arguments[0].getType() == Datum_Type::D_Symbol));
        }
        bool equal_datum(const Datum& a, const Datum& b){
            // 数字按数值比较，整数和有理数可以混比。
            if (is_number(a) && is_number(b)) {
                return compare_numbers(a, b) == 0;
            }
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
            case Datum_Type::D_Rational:
                return compare_numbers(a, b) == 0;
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
                return equal_datum(left.first, right.first)
                    && equal_datum(left.second, right.second);
            }
            case Datum_Type::D_NIL:
                return true;
            default:
                // 过程、Void 等按对象身份比较。
                return a.base.get() == b.base.get();
                //get()取出ASTBase裸指针，然后比较这两个指针是不是同一个地址
            }
        }

        Datum primitive_eq(const std::vector<Datum>& arguments){
            require_exact("eq?", arguments, 2);
            const Datum& a = arguments[0];
            const Datum& b = arguments[1];
            // 项目规定：整数按数值、布尔按真假、符号按名字；
            // 其他对象（有理数、字符、字符串、Pair、过程）按对象身份。(直接比较地址)
            if (a.getType() == Datum_Type::D_Integer
                && b.getType() == Datum_Type::D_Integer) {
                return Datum(new BooleanDatum(
                    std::static_pointer_cast<IntegerDatum>(a.base)->value
                    == std::static_pointer_cast<IntegerDatum>(b.base)->value));
            }
            if (a.getType() == Datum_Type::D_Boolean
                && b.getType() == Datum_Type::D_Boolean) {
                return Datum(new BooleanDatum(
                    std::static_pointer_cast<BooleanDatum>(a.base)->value
                    == std::static_pointer_cast<BooleanDatum>(b.base)->value));
            }
            if (a.getType() == Datum_Type::D_Symbol
                && b.getType() == Datum_Type::D_Symbol) {
                return Datum(new BooleanDatum(
                    std::static_pointer_cast<SymbolDatum>(a.base)->value
                    == std::static_pointer_cast<SymbolDatum>(b.base)->value));
            }
            return Datum(new BooleanDatum(a.base.get() == b.base.get()));
        }
        //把前面的equal_datum的bool值再用Datum包装一遍
        Datum primitive_equal(const std::vector<Datum>& arguments){
            require_exact("equal?", arguments, 2);
            return Datum(new BooleanDatum(equal_datum(arguments[0], arguments[1])));
        }

        Datum primitive_write(const std::vector<Datum>& arguments){
            require_exact("write",arguments,1);
            arguments[0].base->write(std::cout);
            return Datum(make_void());
        }

        Datum primitive_newline(const std::vector<Datum>& arguments)
        {
            require_exact("newline", arguments, 0);
            std::cout << '\n';
            return make_void();
        }

        using PrimitiveFn = std::function<Datum(const std::vector<Datum>&)>;
        struct PrimitiveEntry{
            std::string name;
            PrimitiveFn fun;
        };
        const std::vector<PrimitiveEntry>& primitive_table(){
            static const std::vector<PrimitiveEntry> table = {
                {"+", primitive_add},
                {"-", primitive_sub},
                {"*", primitive_mul},
                {"/", primitive_div},
                {"=", primitive_num_equal},
                {"<", primitive_less},
                {">", primitive_greater},
                {"<=", primitive_less_equal},
                {">=", primitive_greater_equal},
                {"cons", primitive_cons},
                {"car", primitive_car},
                {"cdr", primitive_cdr},
                {"list", primitive_list},
                {"null?", primitive_nullp},
                {"pair?", primitive_pairp},
                {"list?", primitive_listp},
                {"not", primitive_not},
                {"boolean?", primitive_booleanp},
                {"number?", primitive_numberp},
                {"symbol?", primitive_symbolp},
                {"eq?", primitive_eq},
                {"equal?", primitive_equal},
                {"write", primitive_write},
                {"newline", primitive_newline},
            };
            return table;
        }
    }

    EvalResult::EvalResult(Datum value) : result(std::move(value)) {}
    EvalResult::EvalResult(TailCall call) : result(std::move(call)) {}
    EvalResult EvalResult::tail_call(Datum procedure, std::vector<Datum> arguments,
                                     std::shared_ptr<Env> environment)
    {
        return TailCall{std::move(procedure), std::move(arguments), std::move(environment)};
    }

    ProcedureDatum::ProcedureDatum(Datum_Type type) : DatumBase(type) {}
    void ProcedureDatum::write(std::ostream& output) const { output << "#<procedure>"; }

    PrimitiveProcedure::PrimitiveProcedure(
        std::string name, std::function<Datum(const std::vector<Datum>&)> function)
        : ProcedureDatum(Datum_Type::D_Primitive), name(std::move(name)),
          function(std::move(function)) {}
    EvalResult PrimitiveProcedure::apply(const std::vector<Datum>& arguments, Env&) const{
        return EvalResult(function(arguments));
    }

    ClosureProcedure::ClosureProcedure(std::vector<std::string> parameters,
                                       std::optional<std::string> rest_parameter,
                                       std::vector<ASTNode> body,
                                       std::shared_ptr<Env> captured_environment)
        : ProcedureDatum(Datum_Type::D_Closure), parameters(std::move(parameters)),
          rest_parameter(std::move(rest_parameter)), body(std::move(body)),
          captured_environment(std::move(captured_environment)) {}
    EvalResult ClosureProcedure::apply(const std::vector<Datum>& arguments, Env&) const
    {
        // TODO Evaluation: bind arguments in the captured lexical environment.
        if(arguments.size() < parameters.size()){
            throw SchemeException::Evaluator_Error("too few arguments to procedure");
        }
        if(!rest_parameter && arguments.size() != parameters.size()){
            throw SchemeException::Evaluator_Error("too many arguments to procedure");
        }
        auto frame = std::make_shared<Env>(captured_environment);
        for(std::size_t i = 0;i < parameters.size();i++){
            frame -> add(arguments[i]);
        }
        if(rest_parameter){
            const std::vector<Datum> rest(arguments.begin() + parameters.size(),arguments.end());
            frame -> add(vector_to_list(rest));
        }
        if(body.empty()){
            throw SchemeException::Evaluator_Error("procedure has an empty body");
        }
        for(std::size_t i = 0;i < body.size() - 1;i++){
            (void)Evaluator::evaluate(*body[i].get(),*frame,false);
        }
        return body.back()->eval(*frame,true);
    }
    //evaluate返回Datum,但eval只返回EvalResult
    Datum evaluate(const ASTNodeBase& node, Env& environment, bool tail_position)
    {
        // TODO Evaluation: evaluate an AST, including tail calls if implemented.
        EvalResult res = node.eval(environment,false);
        if(auto* val = std::get_if<Datum>(&res.result)){
            return *val;
        }
         // 尾调用：交给 apply 的循环继续执行。
        TailCall call = std::move(std::get<TailCall>(res.result));
        return apply(call.procedure, call.arguments, *call.environment);
    }

    Datum apply(const Datum& procedure, const std::vector<Datum>& arguments, Env& environment)
    {
            Datum current_procedure = procedure;
        std::vector<Datum> current_arguments = arguments;
        std::shared_ptr<Env> current_environment = environment.shared_from_this();

        while (true) {
            // 每次调用前都检查它是不是过程。
            if (current_procedure.getType() != Datum_Type::D_Primitive
            && current_procedure.getType() != Datum_Type::D_Closure) {
                type_error("application", "a procedure");
            }

            const auto proc = std::static_pointer_cast<ProcedureDatum>(
            current_procedure.base);

            EvalResult res = proc->apply(current_arguments, *current_environment);

             // 普通返回值：结束。
            if (auto* value = std::get_if<Datum>(&res.result)) {
                return *value;
            }

            // 尾调用：更新成下一次要调用的过程、参数、环境，然后继续循环。
            TailCall call = std::move(std::get<TailCall>(res.result));
            current_procedure = std::move(call.procedure);
            current_arguments = std::move(call.arguments);
            current_environment = std::move(call.environment);
        }
    }
    std::shared_ptr<Env> make_global_environment(CompileEnv& compile_environment)
    {
        // TODO Evaluation: install primitive names and values in matching slots.
        auto global = std::make_shared<Env>();
        for(const PrimitiveEntry& entry : primitive_table()){
            compile_environment.add(entry.name);
            global->add(Datum(new PrimitiveProcedure(entry.name,entry.fun)));
        }
        return global;
    }
}
