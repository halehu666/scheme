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
        const auto pair = std::static_pointer_cast<PairDatum>(datum);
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
            cur = tmp.second();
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
    template <typename Nodetype,typename... Args>;
    AST::ASTNode make_node(Args&&... args){
        const auto tmp = std::make_shared<Nodetype>(std::forward<Args>(args)...);
        return AST::ASTNode(static_pointer_cast<AST::ASTNodeBase>(tmp));
    }
}

namespace Analyzer {
    AST::ASTNode analyze(const Datum_Utility::Datum&, Frame::CompileEnv&)
    {
        // TODO Analyzer: design the AST and analyze the core language.
        throw SchemeException::Analyzer_Error("Analyzer implementation is incomplete");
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
