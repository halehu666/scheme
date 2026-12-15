#include "Analyzer.h"
#include "Evaluator.h"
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
    Frame::Env& environment, bool interactive){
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
                const auto ast = Analyzer::analyze(source,compile_environment);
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
    // TODO main interactive loop: connect Reader, Analyzer and Evaluation.
    // After Subtask 5, expand each datum before analysis.
    Frame::CompileEnv compile_environment;
    std::shared_ptr<Frame::Env> environment;
    try{
        environment = Evaluator::make_global_environment(compile_environment);
    }catch(std::exception& error){
        report_error(error);
        return 1;
    }
    Reader::CharStream input(std::cin);
    run_repl(input,compile_environment,*environment,stdin_is_interactive());
    return 0;
}