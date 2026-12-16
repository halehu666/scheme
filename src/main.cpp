#include "Analyzer.h"
#include "Evaluator.h"
#include "Expander.h"
#include "Reader.h"
#include <cctype>
#include <cstdio>
#include <exception>
#include <iostream>
#include <memory>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif
namespace{
    using namespace Datum_Utility;
    bool skip_trivia(Reader::CharStream& input){
        while(input.peek() != -1){
            const int ch = input.peek();
            if(std::isspace(static_cast<unsigned char>(ch))){
                input.get(); continue;
            }
            if(ch == ';'){
                while(input.peek() != -1 && input.get() != '\n'){}
                continue;
            }
            return true;
        }
        return false;
    }
    bool read_next(Reader::CharStream& input,Datum& value){
        if(!skip_trivia(input)){
            return false;
        }
        value = Reader::read_datum(input);
        return true;
    }
    void report_error(const std::exception& error){
        std::cerr << "ERROR: " << error.what() << '\n';
    }
    void recover_from_reader_error(Reader::CharStream& input){
        while (input.peek() != -1) {
            const int character = input.get();
            if (character == '\n') {
                break;
            }
        }
    }
    void print_result(const Datum& value){
        if (value.getType() == Datum_Type::D_Void) {
            return;
        }
        value.base->write(std::cout);
        std::cout << '\n';
    }
    // 判断标准输入是否连接在交互式终端上。
    //
    // 为什么不能只看 std::cin：
    //   std::cin 本身没有“是不是终端”的接口，必须取底层文件描述符，
    //   再调用操作系统提供的 isatty。
    //
    // 返回：
    //   true  —— stdin 是终端（人从键盘输入），此时应先打印提示符再阻塞读取；
    //   false —— stdin 是管道或文件重定向（自动化测试），不打印提示符。
    bool stdin_is_interactive(){
#ifdef _WIN32
        return _isatty(_fileno(stdin)) != 0;
#else
        return isatty(fileno(stdin)) != 0;
#endif
    }
    void run_repl(Reader::CharStream& input,Frame::CompileEnv& compile_environment,
    Frame::Env& environment, bool interactive, Expander::Expander& expander){
        Datum source(NilAccessor::nil_datum());
        while(true){
            // 交互终端：先打印并刷新提示符，再阻塞等待输入。
            // 管道/文件重定向：不打印提示符，避免污染自动比较的输出。
            if(interactive){
                std::cout << "scheme> " << std::flush;
            }
            bool get_datum = false;
            try{
                get_datum = read_next(input,source);
            }catch(const std::exception& error){
                report_error(error);
                recover_from_reader_error(input);
                continue;
            }
            if(!get_datum) break;
            try{
                // Subtask 5：先展开派生语法和宏，再把结果交给 Analyzer。
                // 宏定义只注册、不产生运行时表达式，所以 expand_top_level 返回
                // nullopt 时直接跳过，不分析、不求值、不打印。
                const auto expanded = expander.expand_top_level(source);
                if(!expanded){
                    continue;
                }
                // 把本次宏展开产生的卫生性别名登记到编译期环境。
                expander.register_aliases(compile_environment);
                const auto ast = Analyzer::analyze(*expanded,compile_environment);
                const auto value = Evaluator::evaluate(*ast.get(),environment,true);
                //只用于输出不用于计算，是尾位置
                print_result(value);
            }catch(const std::exception& error){
                report_error(error);
            }
        }
    }
}
int main()
{
    Frame::CompileEnv compile_environment;
    std::shared_ptr<Frame::Env> environment;
    try{
        environment = Evaluator::make_global_environment(compile_environment);
    }catch(std::exception& error){
        report_error(error);
        return 1;
    }
    Reader::CharStream input(std::cin);
    // Expander 必须跨输入长期存在：宏定义和别名要保留。
    Expander::Expander expander;
    run_repl(input,compile_environment,*environment,stdin_is_interactive(),expander);
    return 0;
}