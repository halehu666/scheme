#include "Analyzer.h"
#include "Exception.h"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace AST {
    ASTNode::ASTNode(ASTNodeBase* value) : root(value) {}
    ASTNode::ASTNode(std::shared_ptr<ASTNodeBase> value) : root(std::move(value)) {}
    ASTNodeBase* ASTNode::operator->() const { return root.get(); }
    ASTNodeBase& ASTNode::operator*() const { return *root; }
    ASTNodeBase* ASTNode::get() const { return root.get(); }
}

namespace{
    using Datum_Utility::Datum;
    using Datum_Utility::Datum_Type;
    using Datum_Utility::PairDatum;
    using Datum_Utility::SymbolDatum;
    [[noreturn]] void fail(const std::string& message)
    {
        // Incorrect_Form 是 Analyzer_Error 的子类，表示“表达式形状不对”。
        throw SchemeException::Incorrect_Form(message);
    }
    bool is_nil(const Datum& datum){
        return datum.getType() == Datum_Type::D_NIL;
    }
    bool is_symbol(const Datum& datum){
        return datum.getType() == Datum_Type::D_Symbol;
    }
    bool is_pair(const Datum& datum){
        return datum.getType() == Datum_Type::D_Pair;
    }

    std::string symbol_name(const Datum& datum){
        const auto symbol = std::static_pointer_cast<SymbolDatum>(datum.base);
        return symbol -> value;
    }

    std::pair<Datum,Datum> pair_cell(const Datum& datum){
        const auto pair = std::static_pointer_cast<PairDatum>(datum.base);
        return pair -> value;
    }

    // 把一个 proper list 拍平成 vector。
    //
    // 例如 (a b c) 会得到 {a, b, c}。
    // 如果遇到 (a . b) 这种 improper list，就报错：
    //   目前只有 lambda 形参允许 dotted list，其他语法位置（特殊形式、调用）
    //   都必须是 proper list。
    //
    // what 是给报错用的说明，例如 "if form"、"expression"。
    std::vector<Datum> proper_list(const Datum& datum,const std::string& what){
        std::vector<Datum> elements;
        Datum cur = datum;
        while(is_pair(cur)){
            const std::pair<Datum,Datum> tmp = pair_cell(cur);
            elements.push_back(tmp.first);
            cur = tmp.second;
        }
        if(!is_nil(cur)){
            fail(what + " must be a proper list");
        }
        return elements;
    }

     // lambda 形参解析结果：
    //   fixed 存固定参数，例如 (x y)     -> {"x", "y"}
    //   rest  存剩余参数，例如 (x . rest) -> {"x"} + rest = "rest"
    //*这个rest是一个参数列表的名称，只是一个名字
    struct Formals {
        std::vector<std::string> fixed;
        std::optional<std::string> rest;
    };
    void check_dulplicate(const Formals& fl,const std::string& name){
        if(std::find(fl.fixed.begin(),fl.fixed.end(),name) != fl.fixed.end()){
            fail("duplicate lambda parameter: " + name);
        }
        if(fl.rest && *fl.rest == name){
            fail("duplicate lambda parameter: " + name);
        }
    }

    // 解析 lambda 的形参 datum，支持三种形状：
    //   1. 单个符号：         args
    //   2. proper list：      (x y z)
    //   3. dotted list：      (x y . rest)
    // 其他形状（数字、字符串、improper 且尾部不是符号……）都报错。
    Formals parse_formals(const Datum& datum){
        Formals fl;
        if(is_symbol(datum)){
            fl.rest = symbol_name(datum);
            return fl;
        }
        Datum cur = datum;
        while(is_pair(cur)){
            std::pair<Datum,Datum> tmp = pair_cell(cur);
            if(!is_symbol(tmp.first)){
                fail("lambda parameter must be a symbol");
            }
            std::string name = symbol_name(tmp.first);
            check_dulplicate(fl,name);
            fl.fixed.push_back(name);
            cur = tmp.second;
        }
        if(is_symbol(cur)){
            std::string name = symbol_name(cur);
            check_dulplicate(fl,name);
            fl.rest = name;
            return fl;
        }
        if(is_nil(cur)) return fl;
        fail("lambda formals must be a proper or dotted list of symbols");
    }

    std::vector<std::string> formal_slots(const Formals& fl){
        std::vector<std::string> slots = fl.fixed;
        if(fl.rest){
            slots.push_back(*fl.rest);
        }
        return slots;
    }

    template <typename Nodetype,typename... Args>
    AST::ASTNode make_node(Args&&... args){
        const auto tmp = std::make_shared<Nodetype>(std::forward<Args>(args)...);
        return AST::ASTNode(static_pointer_cast<AST::ASTNodeBase>(tmp));
    }

    AST::ASTNode analyze_expression(const Datum& datum,Frame::CompileEnv& environment,bool def);
    //把一串表达式（begin 的 body、lambda 的 body、define 的函数体）变成一个ASTNode的vector返回？
    //实际作用？
    std::vector<AST::ASTNode> analyze_sequence(const std::vector<Datum>& expressions,
    Frame::CompileEnv& environment,bool def){
        std::vector<AST::ASTNode> nodes;
        nodes.reserve(expressions.size());
        for(const Datum& expression: expressions){
            nodes.push_back(analyze_expression(expression,environment,def));
        }
        return nodes;
    }

    int reserve_global(Frame::CompileEnv& environment, const std::string& name)
    {
        const auto& locals = environment.local_vars;
        //如果能找到，说明重复名字了，报错
        if (std::find(locals.begin(), locals.end(), name) != locals.end()) {
            fail("duplicate definition: " + name);
        }
        return environment.add(name).second;
    }
    
    AST::ASTNode make_lambda(const Datum &formal_datum,const std::vector<Datum>& body,
    Frame::CompileEnv& environment){
        Formals formal = parse_formals(formal_datum);
        Frame::CompileEnv local(&environment,formal_slots(formal));
        std::vector<AST::ASTNode> ast_body = analyze_sequence(body,local,false);
        return make_node<AST::LambdaNode>(formal.fixed,formal.rest,std::move(ast_body));
    }

    AST::ASTNode analyze_quote(const std::vector<Datum>& elements){
        if(elements.size() != 2){
            fail("quote expects exactly one datum");
        }
        return make_node<AST::QuoteNode>(elements[1]);
    }

    AST::ASTNode analyze_if(const std::vector<Datum>& elements,Frame::CompileEnv& environment){
        if(elements.size() != 3 && elements.size() != 4){
            fail("if expects a test, a consequent, and an optional alternative");
        }
        AST::ASTNode test = analyze_expression(elements[1],environment,false);
        AST::ASTNode consequent = analyze_expression(elements[2],environment,false);
        std::optional<AST::ASTNode> alternative;
        if(elements.size() == 4){
            alternative = analyze_expression(elements[3],environment,false);
        }
        return make_node<AST::IfNode>(std::move(test),std::move(consequent),std::move(alternative));
    }

     AST::ASTNode analyze_begin(const std::vector<Datum>& elements,
        Frame::CompileEnv& environment,bool definition_context){
        if (elements.size() < 2) {
            fail("begin expects at least one expression");
        }
        const std::vector<Datum> body(elements.begin() + 1, elements.end());
        // begin 自身的定义上下文传给子表达式：
        //   顶层的 (begin (define x 1) x) 允许定义；
        //   表达式里的 (begin (define x 1) x) 不允许。
        return make_node<AST::BeginNode>(analyze_sequence(body, environment, definition_context));
    }

    AST::ASTNode analyze_define(const std::vector<Datum>& elements,
    Frame::CompileEnv& environment,bool def){
        if(def == false || !environment.is_global()){
            fail("define is only allowed at top level");
        }
        if(elements.size() < 3){
            fail("define expects a name or function header and a value/body");
        }
        if(is_symbol(elements[1])){
            if(elements.size() != 3){
                fail("variable define expects exactly one value expression");
            }
            const std::string name = symbol_name(elements[1]);
            int index = reserve_global(environment,name);
            try{
                AST::ASTNode val = analyze_expression(elements[2],environment,false);
                return make_node<AST::DefineNode>(name,0,index,std::move(val));
            }catch(...){//...表示捕获所有的异常类型
                environment.remove_last();
                throw;
            }
        }
        if(is_pair(elements[1])){
            const Datum& target = elements[1];
            std::pair<Datum,Datum> cell = pair_cell(target);
            if(!is_symbol(cell.first)){
                fail("function name in define must be a symbol");
            }
            const std::string name = symbol_name(cell.first);
            const std::vector<Datum>body(elements.begin()+2,elements.end());
            if(body.empty()){
                fail("function define needs at least one body expression");
            }
            const int index = reserve_global(environment,name);
            try{
                // 把 (define (f x) body) 看成 (define f (lambda (x) body))。
                AST::ASTNode val = make_lambda(cell.second,body,environment);
                return make_node<AST::DefineNode>(name,0,index,std::move(val));
            }catch(...){
                environment.remove_last();
                throw;
            }
        }
        fail("define target must be a symbol or a function header");
    }

    AST::ASTNode analyze_set(const std::vector<Datum>& elements,Frame::CompileEnv& environment){
        if(elements.size() != 3){
            fail("set! expects a variable and one value expression");
        }
        if(!is_symbol(elements[1])){
            fail("set! expects a variable and one value expression");
        }
        const std::string name = symbol_name(elements[1]);
        const std::pair<int,int> loc = environment.resolve(name);
        if(loc.first < 0){
            fail("set! of unbound variable: " + name);
        }
        AST::ASTNode val = analyze_expression(elements[2],environment,false);
        return make_node<AST::SetNode>(name,loc.first,loc.second,std::move(val));
    }

    AST::ASTNode analyze_lambda_form(const std::vector<Datum>& elements,Frame::CompileEnv& environment){
        if(elements.size() < 3){
            fail("lambda expects formals and at least one body expression");
        }
        const std::vector<Datum> body(elements.begin() + 2,elements.end());
        return make_lambda(elements[1],body,environment);
    }

    AST::ASTNode analyze_application(const std::vector<Datum>& elements,Frame::CompileEnv& environment){
        AST::ASTNode function = analyze_expression(elements[0],environment,false);
        std::vector<AST::ASTNode> arguments;
        arguments.reserve(elements.size() - 1);
        for(std::size_t i=1;i<elements.size();i++){
            arguments.push_back(analyze_expression(elements[i],environment,false));
        }
        return make_node<AST::ApplicationNode>(std::move(function),std::move(arguments));
    }

    AST::ASTNode analyze_expression(const Datum& expression,Frame::CompileEnv& environment,bool def){
        switch (expression.getType()) {
        case Datum_Type::D_Boolean:
        case Datum_Type::D_Integer:
        case Datum_Type::D_Rational:
        case Datum_Type::D_Character:
        case Datum_Type::D_String:
            return make_node<AST::LiteralNode>(expression);
        // 符号是变量引用：立即解析成 (depth, index)。
        case Datum_Type::D_Symbol: {
            const std::string name = symbol_name(expression);
            const std::pair<int, int> location = environment.resolve(name);
            if (location.first < 0) {
                fail("unbound variable: " + name);
            }
            return make_node<AST::VariableNode>(
                name, location.first, location.second);
        }
        case Datum_Type::D_NIL:
            fail("the empty list is not an expression");
        case Datum_Type::D_Pair:
            break;
        default:
            fail("this datum cannot be used as an expression");
        }
        const std::vector<Datum> elements = proper_list(expression, "expression");
        if (is_symbol(elements[0])) {
            const std::string head = symbol_name(elements[0]);
            // 注意：这里的比较是“按名字”的，只有出现在表头才当特殊形式。
            // 例如 (f quote) 里的 quote 只是普通变量引用。
            if (head == "quote") {
                return analyze_quote(elements);
            }
            if (head == "if") {
                return analyze_if(elements, environment);
            }
            if (head == "begin") {
                return analyze_begin(elements, environment, def);
            }
            if (head == "define") {
                return analyze_define(elements, environment, def);
            }
            if (head == "set!") {
                return analyze_set(elements, environment);
            }
            if (head == "lambda") {
                return analyze_lambda_form(elements, environment);
            }
        }
        // 表头不是特殊形式 -> 过程调用。
        return analyze_application(elements, environment);
    }
}

namespace Analyzer {
    AST::ASTNode analyze(const Datum_Utility::Datum& datum, Frame::CompileEnv& environment)
    {
        // TODO Analyzer: design the AST and analyze the core language.
        return analyze_expression(datum,environment,true);
    }
}

namespace AST{
    namespace{
        using namespace Datum_Utility;
        Datum make_void(){
            return Datum(new VoidDatum());
        }

        bool is_false(const Datum& datum){
            if(datum.getType() != Datum_Type::D_Boolean){
                return false;
            }
            return !std::static_pointer_cast<BooleanDatum>(datum.base)->value;
        }

        long long gcd_abs(long long a,long long b){
            if(a < 0) a = -a;
            if(b < 0) b = -b;
            while(b != 0){
                const long long r = a % b;
                a = b;
                b = r;
            }
            return a == 0 ? 1 : a;//注意
        }

        Datum normalize_number(const Datum& datum){
            if(datum.getType() != Datum_Type::D_Rational){
                return datum;
            }
            const auto frac = std::static_pointer_cast<RationalNumberDatum>(datum.base)->value;
            long long fz = frac.first;
            long long fm = frac.second;
            if(fm == 0){
                throw SchemeException::Evaluator_Error("rational with zero denominator");
            }
            if(fm < 0){
                fm = - fm;
                fz = - fz;
            }
            long long gcd = gcd_abs(fz,fm);
            fz /= gcd;
            fm /= gcd;
            if(fz > INT_MAX || fz < INT_MIN || fm > INT_MAX){
                throw SchemeException::Evaluator_Error("integer overflow");
            }
            if(fm == 1) return Datum(new IntegerDatum(static_cast<int>(fz)));
            return Datum(new RationalNumberDatum(std::make_pair(
            static_cast<int>(fz),static_cast<int>(fm))));
        }
    }
    LiteralNode::LiteralNode(Datum_Utility::Datum value)
        : value_(std::move(value))
    {}
    Evaluator::EvalResult LiteralNode::eval(Frame::Env&, bool) const
    //没有变量传入是可以的，定义了但不用
    {
        // TODO（Subtask 3）：字面量求值就是它自己：
        return Evaluator::EvalResult(normalize_number(value_));
    }
    QuoteNode::QuoteNode(Datum_Utility::Datum datum)
        : datum_(std::move(datum))
    {}
    Evaluator::EvalResult QuoteNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：quote 返回被引用的 datum，不求值：
        return Evaluator::EvalResult(datum_);
    }
    VariableNode::VariableNode(std::string name, int depth, int index)
        : name_(std::move(name)), depth_(depth), index_(index)
    {}
    Evaluator::EvalResult VariableNode::eval(Frame::Env& environment, bool) const
    {
        // TODO（Subtask 3）：按词法地址取值：
        (void)environment;   // 消除“参数未使用”的警告
        return Evaluator::EvalResult(environment.get(depth_, index_));
    }
    // ---------------- IfNode ----------------
    IfNode::IfNode(ASTNode test, ASTNode consequent, std::optional<ASTNode> alternative)
        : test_(std::move(test)),
          consequent_(std::move(consequent)),
          alternative_(std::move(alternative))
    {}
    Evaluator::EvalResult IfNode::eval(Frame::Env& environment, bool tail_position) const
    {
        const Datum test = Evaluator::evaluate(*test_.get(),environment,false);
        //这里test_是ASTNode，get（）直接得到了ASTNode中root（shared类型）所指向的对象
        //(*ASTNodeBase) 再解引用返回ASTNodeBase
        if(!is_false(test)){
            return consequent_->eval(environment,tail_position);
        }
        if(alternative_){
            return (*alternative_)->eval(environment,tail_position);
        }
        return Evaluator::EvalResult(make_void());
    }
    // ---------------- BeginNode ----------------
    BeginNode::BeginNode(std::vector<ASTNode> expressions)
        : expressions_(std::move(expressions))
    {}
    Evaluator::EvalResult BeginNode::eval(Frame::Env& environment, bool tail_position) const
    {
        // TODO（Subtask 3）：按顺序求值；除最后一个外都传 false，
        if(expressions_.size() == 0){
            throw SchemeException::Evaluator_Error("empty begin");
        }
        for(std::size_t i=0;i<expressions_.size()-1;i++){
            (void)Evaluator::evaluate(*expressions_[i].get(),environment,false);
        }
        return expressions_.back()->eval(environment,tail_position);
        //.back()返回的是ASTNode类型，不是指针
    }
    // ---------------- DefineNode ----------------
    DefineNode::DefineNode(std::string name, int depth, int index, ASTNode value)
        : name_(std::move(name)), depth_(depth), index_(index), value_(std::move(value))
    {}
    Evaluator::EvalResult DefineNode::eval(Frame::Env& environment, bool) const
    {
        Datum val = Evaluator::evaluate(*value_.get(),environment,false);
        while(static_cast<int>(environment.slots.size()) < index_){
            environment.add(make_void());
        }
        if(static_cast<int>(environment.slots.size()) == index_){
            environment.add(std::move(val));
        }
        else{
            environment.set(0,index_,std::move(val));
        }
        return Evaluator::EvalResult(make_void());
    }
    // ---------------- SetNode ----------------
    SetNode::SetNode(std::string name, int depth, int index, ASTNode value)
        : name_(std::move(name)), depth_(depth), index_(index), value_(std::move(value))
    {}
    Evaluator::EvalResult SetNode::eval(Frame::Env& environment, bool) const
    {
        Datum val = Evaluator::evaluate(*value_.get(),environment,false);
        environment.set(depth_,index_,std::move(val));
        return Evaluator::EvalResult(make_void());
    }
    // ---------------- LambdaNode ----------------
    LambdaNode::LambdaNode(std::vector<std::string> parameters,
                           std::optional<std::string> rest_parameter,
                           std::vector<ASTNode> body)
        : parameters_(std::move(parameters)),
          rest_parameter_(std::move(rest_parameter)),
          body_(std::move(body))
    {}
    Evaluator::EvalResult LambdaNode::eval(Frame::Env& environment, bool) const
    {
        // 闭包 = 形参 + body + 捕获“定义时的环境”。
        // shared_from_this() 要求 Env 是由 shared_ptr 管理的：
        // 全局环境是 make_shared 创建的，调用帧也是 make_shared 创建的。
        auto closure = std::make_shared<Evaluator::ClosureProcedure>(
            parameters_,
            rest_parameter_,
            body_,
            environment.shared_from_this());
        return Evaluator::EvalResult(Datum(closure));
    }
    // ---------------- ApplicationNode ----------------
    ApplicationNode::ApplicationNode(ASTNode function, std::vector<ASTNode> arguments)
        : function_(std::move(function)), arguments_(std::move(arguments))
    {}
    Evaluator::EvalResult ApplicationNode::eval(Frame::Env& environment, bool tail_position) const
    {
        // 1. 先求值 operator，得到过程。
        Datum function = Evaluator::evaluate(*function_.get(), environment, false);
        // 2. 从左到右求值所有参数。
        std::vector<Datum> arguments;
        arguments.reserve(arguments_.size());
        for (const ASTNode& argument : arguments_) {
            arguments.push_back(
                Evaluator::evaluate(*argument.get(), environment, false));
        }
        // 3. 调用过程。
        // 本版本不做尾递归：tail_position 暂时不用；Bonus A 时可以在这里返回 TailCall。
        if (tail_position) {
            return Evaluator::EvalResult::tail_call(
            std::move(function),
            std::move(arguments),
            environment.shared_from_this());
        }
        return Evaluator::EvalResult(
            Evaluator::apply(function, arguments, environment));
    }
}
