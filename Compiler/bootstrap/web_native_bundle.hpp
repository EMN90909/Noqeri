// SPDX-License-Identifier: MIT OR Apache-2.0
// Stage-0 native web application bundler. Generated app binary embeds the
// Noqeri source and the library component declarations (no runtime files).
// This compiles the bootstrap renderer into a native executable, NOT typed NIR.
#pragma once
#if !defined(_WIN32)
std::string cppRawLiteral(const std::string& source) {
    // Raw literal must use a delimiter no longer than 16 characters.
    for(unsigned long attempt=0;attempt<100000;attempt++) {
        const auto delimiter="NQ"+std::to_string(attempt);
        if(source.find(")"+delimiter+"\"")==std::string::npos)
            return "R\""+delimiter+"("+source+")"+delimiter+"\"";
    }
    throw std::runtime_error("could not safely encode Noqeri source in a C++ literal");
}
fs::path nativeWebCompilerSource(const char* executable) {
    std::vector<fs::path> candidates={
        fs::path(__FILE__).parent_path()/"web_native.cpp",
        fs::current_path()/"Compiler/bootstrap/web_native.cpp",
        fs::absolute(executable).parent_path()/"../share/noqeri/Compiler/bootstrap/web_native.cpp",
        fs::absolute(executable).parent_path()/"../Compiler/bootstrap/web_native.cpp"
    };
    if(const char* configured=std::getenv("NOQERI_WEB_COMPILER_SOURCE"))
        candidates.insert(candidates.begin(),fs::path(configured));
    for(const auto& candidate:candidates) {
        std::error_code error;
        if(fs::is_regular_file(candidate,error))return fs::canonical(candidate);
    }
    throw std::runtime_error("native web bootstrap source not installed; set NOQERI_WEB_COMPILER_SOURCE");
}
// Use a standalone compiler process, never a shell. ccache is optional:
// its content/dependency-aware cache is preferred to an ad-hoc binary cache.
bool webToolAvailable(const std::string& tool) {
    const char* env=std::getenv("PATH");if(!env)return false;
    std::istringstream paths(env);std::string dir;
    while(std::getline(paths,dir,':')){
        if(dir.empty())dir=".";
        const auto candidate=fs::path(dir)/tool;
        std::error_code ec;
        if(fs::is_regular_file(candidate,ec)&&::access(candidate.c_str(),X_OK)==0)return true;
    }
    return false;
}
void runWebCompiler(const std::vector<std::string>& args,const char* stage,bool timing){
    const auto start=std::chrono::steady_clock::now();
    const pid_t pid=::fork();
    if(pid<0)throw std::runtime_error("failed creating native compiler process");
    if(pid==0){
        std::vector<char*> argv;
        for(const auto& arg:args)argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);::execvp(argv[0],argv.data());_exit(127);
    }
    int status=0;pid_t waited;
    do{waited=::waitpid(pid,&status,0);}while(waited<0&&errno==EINTR);
    if(waited<0||!WIFEXITED(status)||WEXITSTATUS(status)!=0)
        throw std::runtime_error(std::string("native C++ bootstrap failed: ")+stage);
    if(timing)std::cerr<<"[noqeri-time] "<<stage<<"="<<
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count()<<"ms\n";
}
void compileApplication(const fs::path& input,const fs::path& executable,const char* self,
                        bool development=false,bool timing=false,bool cache=true) {
    const auto parseStart=std::chrono::steady_clock::now();
    const auto sourceFile=webEntry(input);
    const auto source=readText(sourceFile);
    Project project;
    Parser(source,project).parse();
    if(project.routes.empty())throw std::runtime_error("compiled app requires routes");
    const auto ui=project.uiAlias.empty()?std::string():readText(uiSource(self));
    if(!ui.empty())Parser(ui,project,true).parse();
    for(const auto& [route,nodes]:project.routes){
        if(!validRoute(route))throw std::runtime_error("invalid compiled route "+route);
        std::map<std::string,const Node*> actions;
        validateActions(nodes,project,actions);
    }
    if(project.hasLayout&&layoutSlotCount(project.layout)!=1)
        throw std::runtime_error("compiled layout requires exactly one slot {}");
    if(timing)std::cerr<<"[noqeri-time] web_parse_validate="<<
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-parseStart).count()<<"ms\n";
    const auto engine=nativeWebCompilerSource(self);
    const auto destination=fs::absolute(executable).lexically_normal();
    if(destination==sourceFile)throw std::runtime_error("output would replace Noqeri application source");
    fs::create_directories(destination.parent_path());
    // A private unique staging directory makes concurrent builds independent.
    std::string pattern=(destination.parent_path()/".noqeri-web-build-XXXXXX").string();
    std::vector<char> temp(pattern.begin(),pattern.end());temp.push_back('\0');
    const char* created=::mkdtemp(temp.data());
    if(!created)throw std::runtime_error("cannot create private native build directory");
    const fs::path work(created),driver=work/"app.cpp",engineObject=work/"engine.o",appObject=work/"app.o",partial=work/"app";
    const auto generated=
        std::string("extern int noqeriWebBundledMain(int,char**,const char*,const char*);\n")
        +"int main(int argc,char** argv){return noqeriWebBundledMain(argc,argv,"
        +cppRawLiteral(source)+","+cppRawLiteral(ui)+");}\n";
    try {
        writeText(driver,generated);
        const char* env=std::getenv("CXX");
        const std::string cxx=env&&*env?env:"c++";
        if(cxx.find(' ')!=std::string::npos)throw std::runtime_error("CXX must name one executable, not shell flags");
        const char* disable=std::getenv("NOQERI_WEB_CACHE");
        const bool useCache=cache&&(!disable||std::string(disable)!="0")&&webToolAvailable("ccache");
        const bool cloud=project.database.engine=="supabase"||project.database.engine=="firebase";
        const std::string optimization=development?"-O0":"-O3";
        auto compile=[&](std::vector<std::string> args,const char* stage){
            args.insert(args.begin(),cxx);
            if(useCache)args.insert(args.begin(),"ccache");
            runWebCompiler(args,stage,timing);
        };
        if(timing)std::cerr<<"[noqeri-time] web_engine_cache="<<(useCache?"ccache":"disabled")<<"\n";
        std::vector<std::string> engineArgs={"-std=c++17",optimization,"-pthread","-DNOQERI_WEB_BUNDLED=1","-DNOQERI_WEB_ENGINE_OBJECT=1"};
        if(cloud)engineArgs.emplace_back("-DNOQERI_WEB_CURL=1");
        engineArgs.insert(engineArgs.end(),{"-c",engine.string(),"-o",engineObject.string()});
        compile(std::move(engineArgs),"web_engine_compile");
        // The generated translation unit is deliberately tiny; only its source
        // literal changes on route/view edits. It does not include the engine.
        compile({"-std=c++17",optimization,"-c",driver.string(),"-o",appObject.string()},"web_app_compile");
        std::vector<std::string> link={cxx,"-pthread",engineObject.string(),appObject.string(),"-o",partial.string(),"-ldl"};
        if(!development)link.emplace_back("-s");
        if(cloud)link.emplace_back("-lcurl");
        runWebCompiler(link,"web_link",timing);
        fs::rename(partial,destination);
        std::error_code ignored;fs::remove_all(work,ignored);
    }catch(...){std::error_code ignored;fs::remove_all(work,ignored);throw;}
    std::cout<<"noqeri-web: compiled native self-contained bootstrap app "<<destination<<"\n";
}
#endif
