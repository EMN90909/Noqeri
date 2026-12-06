#include "noe.hpp"
#include <algorithm>
#include <string>
namespace noe { namespace {
bool isBinaryOperator(TokenKind k){
    switch(k){
        case TokenKind::Plus:case TokenKind::Minus:case TokenKind::Slash:case TokenKind::Percent:
        case TokenKind::Caret:case TokenKind::ShiftLeft:case TokenKind::ShiftRight:
        case TokenKind::Equal:case TokenKind::ColonEqual:case TokenKind::EqualEqual:case TokenKind::BangEqual:
        case TokenKind::Less:case TokenKind::LessEqual:case TokenKind::Greater:case TokenKind::GreaterEqual:
        case TokenKind::AndAnd:case TokenKind::OrOr:case TokenKind::As:return true;
        default:return false;
    }
}
bool startsPrefix(TokenKind prev){
    return prev==TokenKind::Colon||prev==TokenKind::ColonEqual||prev==TokenKind::LParen||
           prev==TokenKind::Comma||prev==TokenKind::Equal||prev==TokenKind::As||
           prev==TokenKind::Return||prev==TokenKind::LBracket||prev==TokenKind::Eof||
           prev==TokenKind::LBrace||prev==TokenKind::Semicolon||prev==TokenKind::Tilde||
           isBinaryOperator(prev);
}
}
std::string Formatter::format(const std::string&source,Diagnostics&diagnostics)const{return format(source,diagnostics,FormatStyle::Preserve);}
std::string Formatter::format(const std::string&source,Diagnostics&diagnostics,FormatStyle style)const{
    Lexer lexer(source,diagnostics,0,true);
    auto tokens=lexer.lex();
    if(diagnostics.hasErrors())return source;
    if(style==FormatStyle::Compact){
        for(std::size_t i=0;i<tokens.size();++i){
            if(tokens[i].kind==TokenKind::Function)tokens[i].lexeme="fn";
            else if(tokens[i].kind==TokenKind::Record)tokens[i].lexeme="struct";
            else if(tokens[i].kind==TokenKind::Let&&i+2<tokens.size()&&tokens[i+1].kind==TokenKind::Identifier){
                if(tokens[i+2].kind==TokenKind::Equal){
                    tokens[i+2].kind=TokenKind::ColonEqual;tokens[i+2].lexeme=":=";
                    tokens.erase(tokens.begin()+static_cast<std::ptrdiff_t>(i));--i;
                }else if(tokens[i+2].kind==TokenKind::Colon){
                    int depth=0;
                    for(std::size_t k=i+3;k<tokens.size();++k){
                        if(tokens[k].kind==TokenKind::LBracket||tokens[k].kind==TokenKind::LParen)++depth;
                        else if(tokens[k].kind==TokenKind::RBracket||tokens[k].kind==TokenKind::RParen){if(depth>0)--depth;else break;}
                        else if(depth==0&&tokens[k].kind==TokenKind::Equal){
                            tokens[k].kind=TokenKind::ColonEqual;tokens[k].lexeme=":=";
                            tokens.erase(tokens.begin()+static_cast<std::ptrdiff_t>(i));--i;break;
                        }else if(depth==0&&(tokens[k].kind==TokenKind::Semicolon||tokens[k].kind==TokenKind::LBrace||tokens[k].kind==TokenKind::RBrace||tokens[k].kind==TokenKind::Eof))break;
                    }
                }
            }
        }
    }else if(style==FormatStyle::Readable){
        for(std::size_t i=0;i<tokens.size();++i){
            if(tokens[i].kind==TokenKind::Function)tokens[i].lexeme="function";
            else if(tokens[i].kind==TokenKind::Record)tokens[i].lexeme="record";
            else if(tokens[i].kind==TokenKind::ColonEqual&&i>0){
                tokens[i].kind=TokenKind::Equal;tokens[i].lexeme="=";
                std::size_t declStart=i;
                const bool untypedWalrus=tokens[i-1].kind==TokenKind::Identifier&&
                    (i<2||(tokens[i-2].kind!=TokenKind::Colon&&tokens[i-2].kind!=TokenKind::Star&&
                           tokens[i-2].kind!=TokenKind::Ampersand&&tokens[i-2].kind!=TokenKind::RBracket&&
                           tokens[i-2].kind!=TokenKind::Volatile&&tokens[i-2].lexeme!="mut"));
                if(untypedWalrus)declStart=i-1;
                else{
                    int depth=0;
                    for(std::size_t k=i;k>0;--k){
                        TokenKind tk=tokens[k-1].kind;
                        if(tk==TokenKind::RBracket||tk==TokenKind::RParen)++depth;
                        else if(tk==TokenKind::LBracket||tk==TokenKind::LParen){if(depth>0)--depth;else break;}
                        else if(depth==0&&tk==TokenKind::Colon&&k>=2){declStart=k-2;break;}
                    }
                }
                if(declStart<i){
                    Token letTok{TokenKind::Let,"let",tokens[declStart].span};
                    tokens.insert(tokens.begin()+static_cast<std::ptrdiff_t>(declStart),letTok);
                    ++i;
                }
            }
        }
    }
    std::string out;int indent=0;bool lineStart=true;bool inLambdaParams=false;TokenKind prev=TokenKind::Eof;
    auto writeIndent=[&]{if(lineStart){out.append(static_cast<std::size_t>(indent)*4,' ');lineStart=false;}};
    auto trimSpace=[&]{while(!out.empty()&&(out.back()==' '||out.back()=='\t'))out.pop_back();};
    auto space=[&]{if(!out.empty()&&out.back()!=' '&&out.back()!='\n')out.push_back(' ');};
    auto newline=[&]{trimSpace();if(out.empty()||out.back()!='\n')out.push_back('\n');lineStart=true;};
    for(const auto&t:tokens){
        if(t.kind==TokenKind::Eof)break;
        if(t.kind==TokenKind::LineComment){writeIndent();space();out+=t.lexeme;newline();prev=t.kind;continue;}
        if(t.kind==TokenKind::BlockComment){writeIndent();space();out+=t.lexeme;newline();prev=t.kind;continue;}
        if(t.kind==TokenKind::RBrace){if(!lineStart)newline();indent=std::max(0,indent-1);writeIndent();out.push_back('}');newline();prev=t.kind;continue;}
        if(t.kind==TokenKind::LBrace){writeIndent();space();out.push_back('{');newline();++indent;prev=t.kind;continue;}
        if(t.kind==TokenKind::Semicolon){trimSpace();out.push_back(';');newline();prev=t.kind;continue;}
        writeIndent();
        if(t.kind==TokenKind::Comma){trimSpace();out+=", ";}
        else if(t.kind==TokenKind::Colon){trimSpace();out+=": ";}
        else if(t.kind==TokenKind::Dot||t.kind==TokenKind::DotDot||t.kind==TokenKind::DotDotEqual){trimSpace();out+=t.lexeme;}
        else if(t.kind==TokenKind::LBracket){trimSpace();out.push_back('[');}
        else if(t.kind==TokenKind::RBracket){trimSpace();out.push_back(']');}
        else if(t.kind==TokenKind::LParen){if(prev==TokenKind::If||prev==TokenKind::While)space();else trimSpace();out.push_back('(');}
        else if(t.kind==TokenKind::RParen){trimSpace();out.push_back(')');}
        else if(t.kind==TokenKind::Question){trimSpace();out.push_back('?');}
        else if(isBinaryOperator(t.kind)){trimSpace();space();out+=t.lexeme;out.push_back(' ');}
        else if(t.kind==TokenKind::Pipe){
            if(inLambdaParams){trimSpace();if(prev==TokenKind::Pipe)out.push_back(' ');out+="| ";inLambdaParams=false;}
            else if(startsPrefix(prev)){space();out.push_back('|');inLambdaParams=true;}
            else{trimSpace();space();out+="| ";}
        }else if(t.kind==TokenKind::Star||t.kind==TokenKind::Ampersand||t.kind==TokenKind::Bang||t.kind==TokenKind::Tilde){
            const bool prefix=startsPrefix(prev);
            if(!prefix&&t.kind!=TokenKind::Bang&&t.kind!=TokenKind::Tilde){trimSpace();space();out+=t.lexeme;out.push_back(' ');}
            else{trimSpace();if(prev!=TokenKind::Eof&&prev!=TokenKind::LParen&&prev!=TokenKind::LBracket&&!lineStart)space();out+=t.lexeme;}
        }else{
            const bool tightAfter=prev==TokenKind::LParen||prev==TokenKind::LBracket||prev==TokenKind::Dot||prev==TokenKind::DotDot||prev==TokenKind::DotDotEqual||prev==TokenKind::Bang||prev==TokenKind::Tilde||(prev==TokenKind::Pipe&&inLambdaParams)||((prev==TokenKind::Star||prev==TokenKind::Ampersand)&&!out.empty()&&out.back()==(prev==TokenKind::Star?'*':'&'));
            if(!tightAfter&&prev!=TokenKind::Eof&&prev!=TokenKind::LBrace&&prev!=TokenKind::LineComment&&prev!=TokenKind::BlockComment&&prev!=TokenKind::At&&!isBinaryOperator(prev))space();
            out+=t.lexeme;
        }
        prev=t.kind;
    }
    if(!lineStart)newline();
    return out;
}
} // namespace noe
