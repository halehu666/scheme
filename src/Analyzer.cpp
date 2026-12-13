#include "Analyzer.h"
#include "Exception.h"

#include <utility>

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

    AST::ASTNode analyze_if(const std::vector<Datum>& elements,Frame::CompileEnv environment){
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
    LiteralNode::LiteralNode(Datum_Utility::Datum value)
        : value_(std::move(value))
    {}
    Evaluator::EvalResult LiteralNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：字面量求值就是它自己：
        //     return Evaluator::EvalResult(value_);
        throw std::logic_error("TODO Evaluation: LiteralNode::eval is not implemented");
    }
        QuoteNode::QuoteNode(Datum_Utility::Datum datum)
        : datum_(std::move(datum))
    {}
    Evaluator::EvalResult QuoteNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：quote 返回被引用的 datum，不求值：
        //     return Evaluator::EvalResult(datum_);
        throw std::logic_error("TODO Evaluation: QuoteNode::eval is not implemented");
    }
    // ---------------- VariableNode ----------------
    VariableNode::VariableNode(std::string name, int depth, int index)
        : name_(std::move(name)), depth_(depth), index_(index)
    {}
    Evaluator::EvalResult VariableNode::eval(Frame::Env& environment, bool) const
    {
        // TODO（Subtask 3）：按词法地址取值：
        //     return Evaluator::EvalResult(environment.get(depth_, index_));
        (void)environment;   // 消除“参数未使用”的警告
        throw std::logic_error("TODO Evaluation: VariableNode::eval is not implemented");
    }
    // ---------------- IfNode ----------------
    IfNode::IfNode(ASTNode test, ASTNode consequent, std::optional<ASTNode> alternative)
        : test_(std::move(test)),
          consequent_(std::move(consequent)),
          alternative_(std::move(alternative))
    {}
    Evaluator::EvalResult IfNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：
        //   1. 求值 test_（非尾位置）；
        //   2. Scheme 只有 #f 为假，其余都为真；
        //   3. 真 -> 求值 consequent_，假 -> 有 alternative_ 就求值它，
        //      没有就返回 Void；
        //   4. 被选中的分支使用外层传进来的 tail_position。
        throw std::logic_error("TODO Evaluation: IfNode::eval is not implemented");
    }
    // ---------------- BeginNode ----------------
    BeginNode::BeginNode(std::vector<ASTNode> expressions)
        : expressions_(std::move(expressions))
    {}
    Evaluator::EvalResult BeginNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：按顺序求值；除最后一个外都传 false，
        // 最后一个传 tail_position，并把它的结果作为整个 begin 的结果。
        throw std::logic_error("TODO Evaluation: BeginNode::eval is not implemented");
    }
    // ---------------- DefineNode ----------------
    DefineNode::DefineNode(std::string name, int depth, int index, ASTNode value)
        : name_(std::move(name)), depth_(depth), index_(index), value_(std::move(value))
    {}
    Evaluator::EvalResult DefineNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：
        //   Datum value = Evaluator::evaluate(*value_.get(), env, false);
        //   env.add(value);          // 追加到全局帧末尾，顺序与 CompileEnv 对齐
        //   return Evaluator::EvalResult(Datum(new VoidDatum()));
        throw std::logic_error("TODO Evaluation: DefineNode::eval is not implemented");
    }
    // ---------------- SetNode ----------------
    SetNode::SetNode(std::string name, int depth, int index, ASTNode value)
        : name_(std::move(name)), depth_(depth), index_(index), value_(std::move(value))
    {}
    Evaluator::EvalResult SetNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：
        //   Datum value = Evaluator::evaluate(*value_.get(), env, false);
        //   env.set(depth_, index_, value);
        //   return Evaluator::EvalResult(Datum(new VoidDatum()));
        throw std::logic_error("TODO Evaluation: SetNode::eval is not implemented");
    }
    // ---------------- LambdaNode ----------------
    LambdaNode::LambdaNode(std::vector<std::string> parameters,
                           std::optional<std::string> rest_parameter,
                           std::vector<ASTNode> body)
        : parameters_(std::move(parameters)),
          rest_parameter_(std::move(rest_parameter)),
          body_(std::move(body))
    {}
    Evaluator::EvalResult LambdaNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：闭包 = 形参 + body + 捕获“定义时环境”：
        //   auto closure = std::make_shared<Evaluator::ClosureProcedure>(
        //       parameters_, rest_parameter_, body_, env.shared_from_this());
        //   return Evaluator::EvalResult(Datum(closure));
        throw std::logic_error("TODO Evaluation: LambdaNode::eval is not implemented");
    }
    // ---------------- ApplicationNode ----------------
    ApplicationNode::ApplicationNode(ASTNode function, std::vector<ASTNode> arguments)
        : function_(std::move(function)), arguments_(std::move(arguments))
    {}
    Evaluator::EvalResult ApplicationNode::eval(Frame::Env&, bool) const
    {
        // TODO（Subtask 3）：
        //   1. 求值 function_ 得到过程；
        //   2. 从左到右求值 arguments_；
        //   3. 如果处于尾位置，可以返回 TailCall；否则调用 Evaluator::apply。
        throw std::logic_error("TODO Evaluation: ApplicationNode::eval is not implemented");
    }
}
