#ifndef SCHEME_PRO_ANALYZER_H
#define SCHEME_PRO_ANALYZER_H

#include "Datum.h"
#include "Evaluator.h"
#include "Frame.h"
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <memory>

namespace AST {
    class ASTNodeBase {
    public:
        virtual ~ASTNodeBase() = default;
        virtual Evaluator::EvalResult eval(Frame::Env&, bool tail_position) const = 0;
    };

    class ASTNode {
    public:
        std::shared_ptr<ASTNodeBase> root;
        ASTNode(ASTNodeBase*);
        explicit ASTNode(std::shared_ptr<ASTNodeBase>);
        ASTNodeBase* operator->() const;
        ASTNodeBase& operator*() const;
        [[nodiscard]] ASTNodeBase* get() const;
    };

    class LiteralNode final : public ASTNodeBase{
    public:
        explicit LiteralNode(Datum_Utility::Datum value);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        Datum_Utility::Datum value_;
    };

    class QuoteNode final : public ASTNodeBase {
    public:
        explicit QuoteNode(Datum_Utility::Datum datum);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        Datum_Utility::Datum datum_;
    };

    class VariableNode final : public ASTNodeBase {
    public:
        VariableNode(std::string name, int depth, int index);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        std::string name_;
        int depth_;
        int index_;
    };

    class IfNode final : public ASTNodeBase {
    public:
        IfNode(ASTNode test, ASTNode consequent, std::optional<ASTNode> alternative);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        ASTNode test_;
        ASTNode consequent_;
        std::optional<ASTNode> alternative_;
    };

    class BeginNode final : public ASTNodeBase {
    public:
        explicit BeginNode(std::vector<ASTNode> expressions);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        std::vector<ASTNode> expressions_;
    };

    class DefineNode final : public ASTNodeBase {
    public:
        DefineNode(std::string name, int depth, int index, ASTNode value);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        std::string name_;
        int depth_;
        int index_;
        ASTNode value_;
    };

    class SetNode final : public ASTNodeBase {
    public:
        SetNode(std::string name, int depth, int index, ASTNode value);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        std::string name_;
        int depth_;
        int index_;
        ASTNode value_;
    };

    class LambdaNode final : public ASTNodeBase {
    public:
        LambdaNode(std::vector<std::string> parameters,
                   std::optional<std::string> rest_parameter,
                   std::vector<ASTNode> body);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        std::vector<std::string> parameters_;
        std::optional<std::string> rest_parameter_;
        std::vector<ASTNode> body_;
    };

    class ApplicationNode final : public ASTNodeBase {
    public:
        ApplicationNode(ASTNode function, std::vector<ASTNode> arguments);
        Evaluator::EvalResult eval(Frame::Env&, bool) const override;
    private:
        ASTNode function_;
        std::vector<ASTNode> arguments_;
    };
}

namespace Analyzer {
    AST::ASTNode analyze(const Datum_Utility::Datum&, Frame::CompileEnv&);
}

#endif
