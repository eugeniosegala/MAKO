/* SPDX-License-Identifier: GPL-3.0-or-later */
// The Renderer's side of the mako-fg-host protocol, against a fake program, so no MAKO FG file is needed.
#include "mako_fg.hpp"
#include "mako-backend/mako.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <spawn.h>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
extern char** environ;
using namespace mako::backend;
#if defined(MAKO_TEST_GAME_THREAD_STORAGE)
// Some games carry over a megabyte of static thread-local storage (1.14 MiB observed), which glibc places inside
// every new thread's stack, the program's watcher included.
thread_local std::array<char,2*1024*1024> gameThreadStorage{};
#endif
namespace {
bool picker(const std::string& name,const std::pair<const std::string&,const std::string&>& ids,const std::optional<std::string>&) {
    return name=="Fake GPU"&&ids.first=="0x1002"&&ids.second=="0x7480";
}
std::unique_ptr<ContextImpl> openContext(MakoFG& host) {
    const auto descriptor=[]{return open("/dev/null",O_RDONLY|O_CLOEXEC);};
    std::array<int,2> sources{descriptor(),descriptor()},outputs{descriptor(),descriptor()};std::array<int,1> sync{descriptor()};
    ls::FileDescriptorScope a{sources},b{outputs},c{sync};
    return host.open(a,b,c,1280,720,FrameEncoding::Sdr8,1.25F,2);
}
template<class Action> std::string failure(Action action) {
    try {action();} catch(const std::exception& error) {return error.what();}
    return {};
}
void useContext() {
    setenv("FAKE_HOST_MODE","",1);
    MakoFG host(picker,"/unused",false);
    assert(host.supportsPackedHdr10());
    auto context=openContext(host);
    const std::array<float,2> two{0.25F,0.5F};const std::array<float,3> three{0.25F,0.5F,0.75F};
    // The fake refuses a batch with mapped input, so each accepted batch shows the Renderer leaves those fields zero
    // without a mapped control.
    context->scheduleFrames(two,{});
    context->scheduleFrameHistory({});
    context->scheduleFrames();
    assert(context->waitForIdle(0));
    context->enableFrameProfiling();
    const auto profile=context->readFrameProfile();
    assert(profile.gpuSpanUs==125&&profile.gpuGeneratedUs.size()==2&&profile.gpuGeneratedUs[1]==7);
    // A failure the host reports is an ordinary error, and the context stays usable.
    assert(failure([&]{context->scheduleFrames(three,{});})=="fake schedule failure");
    context->scheduleFrames(two,{});
    // Every batch, history-only included, carries the time between its two real frames in seconds. The fake refuses
    // any nonzero interval with the value it received, so the last call proves a negative interval travels as unknown.
    const std::array<float,1> one{0.5F};
    assert(failure([&]{context->scheduleFrames(one,std::chrono::milliseconds(25));})=="fake interval 0.025 count 1");
    assert(failure([&]{context->scheduleFrameHistory(std::chrono::microseconds(22222));})=="fake interval 0.022222 count 0");
    context->scheduleFrames(two,-std::chrono::milliseconds(5));
    // Mapped input travels once, with the next batch or history update, in fields only Open otherwise reads.
    FrameInput input;input.flags=FrameInput::cameraMapped|FrameInput::movementMapped;
    input.camera={0.5F,-0.25F};input.movement={0.0F,1.0F};
    context->setFrameInput(input);
    assert(failure([&]{context->scheduleFrames(two,{});})=="fake input 3 camera 0.5 -0.25 movement 0 1 boost 0 count 2");
    context->scheduleFrames(two,{});
    context->setFrameInput(input);
    assert(failure([&]{context->scheduleFrameHistory({});})=="fake input 3 camera 0.5 -0.25 movement 0 1 boost 0 count 0");
    context->setFrameInput({});context->scheduleFrames(two,{});
    // Boost and both controls must survive the same request, then clear together.
    input.motionBoost=2;
    context->setFrameInput(input);
    assert(failure([&]{context->scheduleFrames(two,{});})=="fake input 3 camera 0.5 -0.25 movement 0 1 boost 2 count 2");
    context->scheduleFrames(two,{});
    // No control device required. Each update lasts one batch, even for history only.
    FrameInput effect;
    effect.motionBoost=3;
    context->setFrameInput(effect);
    assert(failure([&]{context->scheduleFrames(two,{});})=="fake boost 3 count 2");
    context->scheduleFrames(two,{});
    effect.motionBoost=1;
    context->setFrameInput(effect);
    assert(failure([&]{context->scheduleFrameHistory({});})=="fake boost 1 count 0");
    context->scheduleFrameHistory({});
}
void lostHost() {
    setenv("FAKE_HOST_MODE","crash",1);
    MakoFG host(picker,"/unused",false);
    auto context=openContext(host);
    const std::array<float,3> three{0.25F,0.5F,0.75F};const std::array<float,1> one{0.5F};
    // The game keeps running: every later call fails at once, and closing the context does not hang.
    const auto start=std::chrono::steady_clock::now();
    assert(failure([&]{context->scheduleFrames(three,{});})=="MAKO FG host stopped responding");
    assert(failure([&]{context->scheduleFrames(one,{});})=="MAKO FG host stopped responding");
    // A lost host has no work left: gates that wait for idle continue, and nothing fails again.
    assert(context->lost()&&context->waitForIdle(0));
    // A replacement serves new contexts, a second report of the same loss starts nothing,
    // and the limit stops a program that keeps failing from restarting forever.
    const std::array<float,2> two{0.25F,0.5F};
    for(int restart=0;restart<3;restart++) {
        assert(host.restart(*context));
        assert(host.restart(*context));
        auto replacement=openContext(host);
        replacement->scheduleFrames(two,{});
        assert(failure([&]{replacement->scheduleFrames(three,{});})=="MAKO FG host stopped responding");
        context=std::move(replacement);
    }
    assert(!host.restart(*context));
    context.reset();
    assert(std::chrono::steady_clock::now()-start<std::chrono::seconds(2));
}
// A swapchain created during an outage starts a replacement, and a replacement that dies is itself replaced.
void outageRecovery() {
    setenv("FAKE_HOST_MODE","crash",1);
    MakoFG host(picker,"/unused",false);
    const std::array<float,3> three{0.25F,0.5F,0.75F};
    const std::array<float,2> two{0.25F,0.5F};
    auto first=openContext(host);
    assert(failure([&]{first->scheduleFrames(three,{});})=="MAKO FG host stopped responding");
    const auto settled=std::chrono::steady_clock::now();
    while(std::chrono::steady_clock::now()-settled<std::chrono::milliseconds(50))std::this_thread::sleep_for(std::chrono::milliseconds(5));
    auto duringOutage=openContext(host);
    duringOutage->scheduleFrames(two,{});
    assert(failure([&]{duringOutage->scheduleFrames(three,{});})=="MAKO FG host stopped responding");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // The first context is two programs old, and the program it would find is gone too.
    assert(host.restart(*first));
    auto replacement=openContext(host);
    replacement->scheduleFrames(two,{});
}
// Selecting HDR10's transport can be the first request a new swapchain sends to a program that has gone.
void hdrDuringOutage() {
    setenv("FAKE_HOST_MODE","crash",1);
    MakoFG host(picker,"/unused",false);
    const std::array<float,3> three{0.25F,0.5F,0.75F};
    auto context=openContext(host);
    assert(failure([&]{context->scheduleFrames(three,{});})=="MAKO FG host stopped responding");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    assert(host.supportsPackedHdr10());
    auto replacement=openContext(host);
    replacement->scheduleFrames(std::array<float,2>{0.25F,0.5F},{});
}
// The program is 64-bit for every game, so a 32-bit game can reach it from another driver build.
void driverIdentity() {
    setenv("FAKE_HOST_MODE","",1);
    DriverIdentity same;same.driver.fill(7);same.device.fill(9);
    {MakoFG host(picker,"/unused",false,same);auto context=openContext(host);}
    auto otherDriver=same,otherDevice=same;otherDriver.driver[0]=1;otherDevice.device[0]=1;
    assert(failure([&]{MakoFG host(picker,"/unused",false,otherDriver);})=="mako-fg-host and the game are using different graphics drivers");
    auto both = otherDevice;
    both.driver = otherDriver.driver;
    for (const auto& mismatch : {otherDevice, both})
        assert(failure([&]{MakoFG host(picker,"/unused",false,mismatch);}) ==
            "MAKO FG requires the game's GPU. Clear the GPU override or select the GPU running the game.");
}
// A game's thread can be stuck behind the lost program's timeline, so losing it must not depend on any request.
void lostWhileIdle() {
    setenv("FAKE_HOST_MODE","die-while-idle",1);
    MakoFG host(picker,"/unused",false);
    auto context=openContext(host);
    std::atomic<int> released{0};
    context->setLossHandler([&]{released++;});
    const auto start=std::chrono::steady_clock::now();
    while(!released&&std::chrono::steady_clock::now()-start<std::chrono::seconds(2))
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    assert(released==1&&context->lost());
    // A handler set after the loss runs at once, and neither runs twice.
    std::atomic<int> late{0};
    context->setLossHandler([&]{late++;});
    assert(late==1&&released==1);
    context.reset();
}
void refusedHosts(const char* path) {
    for(const char* mode:{"old-protocol","other-layout"}) {
        setenv("FAKE_HOST_MODE",mode,1);
        assert(failure([]{MakoFG host(picker,"/unused",false);})=="MAKO FG host does not match this Renderer");
    }
    setenv("MAKO_FG_HOST","/nonexistent/mako-fg-host",1);
    assert(failure([]{MakoFG host(picker,"/unused",false);})=="Unable to start mako-fg-host");
    setenv("MAKO_FG_HOST",path,1);
}
void leavesNothingBehind() {
    // Each start exits its first process at once, so this process never has a child to reap.
    assert(waitpid(-1,nullptr,WNOHANG)==-1&&errno==ECHILD);
}
// The file the fake program ran as, and its library search path.
std::pair<std::string,std::string> startedAs(const std::filesystem::path& report) {
    std::ifstream file(report);std::pair<std::string,std::string> lines;
    std::getline(file,lines.first);std::getline(file,lines.second);
    return lines;
}
// The Mesa and NVIDIA variables the program received, sorted.
std::vector<std::string> hostCacheVariables(const std::filesystem::path& report) {
    std::ifstream file(report);std::string line;std::vector<std::string> variables;
    std::getline(file,line);std::getline(file,line);
    while(std::getline(file,line))variables.push_back(line);
    std::ranges::sort(variables);return variables;
}
// Steam gives each game a shader cache of its own, for Mesa and for NVIDIA's driver. The program serves every game, so it
// shares one MAKO cache that mako-cli prepare-mako-fg can fill before the first game starts.
void sharedShaderCache() {
    const auto folder=std::filesystem::temp_directory_path()/("mako-fg-shader-cache-"+std::to_string(getpid()));
    const auto report=folder/"report",shared=folder/"cache/mako-render/mako-fg";
    const std::string steam="/steam/steamapps/shadercache/302510";
    std::filesystem::create_directories(folder);
    const std::string testCache=std::getenv("XDG_CACHE_HOME");
    setenv("FAKE_HOST_MODE","",1);setenv("FAKE_HOST_REPORT",report.c_str(),1);setenv("XDG_CACHE_HOME",(folder/"cache").c_str(),1);
    setenv("MESA_GLSL_CACHE_DIR",steam.c_str(),1);setenv("MESA_DISK_CACHE_SINGLE_FILE","1",1);
    setenv("MESA_DISK_CACHE_READ_ONLY_FOZ_DBS","steam_cache,steam_precompiled",1);setenv("MESA_SHADER_CACHE_MAX_SIZE","2G",1);
    setenv("__GL_SHADER_DISK_CACHE","1",1);setenv("__GL_SHADER_DISK_CACHE_PATH",(steam+"/nvidiav1").c_str(),1);
    setenv("__GL_SHADER_DISK_CACHE_SKIP_CLEANUP","1",1);setenv("__GL_SHADER_DISK_CACHE_APP_NAME","steam_app_302510",1);
    setenv("__GL_SHADER_DISK_CACHE_READ_ONLY_APP_NAME","steam_app_302510_precompiled",1);
    const std::vector<std::string> steamMesa{"MESA_DISK_CACHE_READ_ONLY_FOZ_DBS=steam_cache,steam_precompiled",
        "MESA_DISK_CACHE_SINGLE_FILE=1","MESA_GLSL_CACHE_DIR="+steam};
    const auto sorted=[](std::vector<std::string> values){std::ranges::sort(values);return values;};
    {MakoFG host(picker,"/unused",false);}
    // Drivers create only the last folder of the path they are given, so the Renderer creates the rest.
    assert(std::filesystem::is_directory(shared)&&std::filesystem::is_directory(shared/"nvidia"));
    // NVIDIA files entries under the partition name, so every game and mako-cli give the program the same one.
    assert((hostCacheVariables(report)==sorted({"MESA_SHADER_CACHE_DIR="+shared.string(),"MESA_SHADER_CACHE_MAX_SIZE=2G",
        "__GL_SHADER_DISK_CACHE=1","__GL_SHADER_DISK_CACHE_APP_NAME=mako-fg-host","__GL_SHADER_DISK_CACHE_PATH="+(shared/"nvidia").string(),
        "__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1"})));
    // A disabled cache stays disabled with the game's settings, each driver on its own.
    setenv("MESA_SHADER_CACHE_DISABLE","True",1);
    {MakoFG host(picker,"/unused",false);}
    auto expected=steamMesa;
    for(const std::string& extra:std::vector<std::string>{"MESA_SHADER_CACHE_DISABLE=True","MESA_SHADER_CACHE_MAX_SIZE=2G","__GL_SHADER_DISK_CACHE=1",
            "__GL_SHADER_DISK_CACHE_APP_NAME=mako-fg-host","__GL_SHADER_DISK_CACHE_PATH="+(shared/"nvidia").string(),
            "__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1"})expected.push_back(extra);
    assert(hostCacheVariables(report)==sorted(expected));
    setenv("__GL_SHADER_DISK_CACHE","0",1);
    {MakoFG host(picker,"/unused",false);}
    expected=steamMesa;
    for(const std::string& extra:std::vector<std::string>{"MESA_SHADER_CACHE_DISABLE=True","MESA_SHADER_CACHE_MAX_SIZE=2G","__GL_SHADER_DISK_CACHE=0",
            "__GL_SHADER_DISK_CACHE_APP_NAME=steam_app_302510","__GL_SHADER_DISK_CACHE_PATH="+steam+"/nvidiav1",
            "__GL_SHADER_DISK_CACHE_READ_ONLY_APP_NAME=steam_app_302510_precompiled","__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1"})expected.push_back(extra);
    assert(hostCacheVariables(report)==sorted(expected));
    for(const char* name:{"FAKE_HOST_REPORT","MESA_GLSL_CACHE_DIR","MESA_DISK_CACHE_SINGLE_FILE","MESA_DISK_CACHE_READ_ONLY_FOZ_DBS",
            "MESA_SHADER_CACHE_MAX_SIZE","MESA_SHADER_CACHE_DISABLE","__GL_SHADER_DISK_CACHE","__GL_SHADER_DISK_CACHE_PATH",
            "__GL_SHADER_DISK_CACHE_SKIP_CLEANUP","__GL_SHADER_DISK_CACHE_APP_NAME","__GL_SHADER_DISK_CACHE_READ_ONLY_APP_NAME"})unsetenv(name);
    setenv("XDG_CACHE_HOME",testCache.c_str(),1);
    std::filesystem::remove_all(folder);
}
// A prepared shader cache is recognised by the program and package a game would load, so a changed file prepares again.
void installIdentity(const char* fake) {
    const auto folder=std::filesystem::temp_directory_path()/("mako-fg-identity-"+std::to_string(getpid()));
    const auto program=folder/"mako-fg-host";
    std::filesystem::create_directories(folder/"model");std::filesystem::create_directories(folder/"other");
    std::filesystem::copy_file(fake,program);
    std::ofstream(folder/"model/weights.bin")<<"weights";std::ofstream(folder/"model/ops.spv")<<"operators";
    std::ofstream(folder/"other/ops.spv")<<"operators";
    setenv("MAKO_FG_HOST",program.c_str(),1);
    const auto first=makoFgInstallIdentity();
    assert(first.size()==64&&first==makoFgInstallIdentity());
    // The program finds its model beside its resolved file, so a link to it identifies the same release.
    std::filesystem::create_directories(folder/"link/model");
    std::filesystem::create_symlink(program,folder/"link/mako-fg-host");
    std::ofstream(folder/"link/model/ops.spv")<<"unrelated";
    setenv("MAKO_FG_HOST",(folder/"link/mako-fg-host").c_str(),1);
    assert(makoFgInstallIdentity()==first);
    setenv("MAKO_FG_HOST",program.c_str(),1);
    std::ofstream(folder/"model/ops.spv")<<"other operators";
    const auto changedModel=makoFgInstallIdentity();assert(changedModel!=first);
    setenv("MAKO_FG_PACKAGE",(folder/"other").c_str(),1);
    assert(makoFgInstallIdentity()!=changedModel);
    unsetenv("MAKO_FG_PACKAGE");
    std::ofstream(program,std::ios::app)<<'\0';
    assert(makoFgInstallIdentity()!=changedModel);
    std::filesystem::remove(program);
    assert(!failure([]{static_cast<void>(makoFgInstallIdentity());}).empty());
    setenv("MAKO_FG_HOST",fake,1);
    std::filesystem::remove_all(folder);
}
// Runs in this test started again through a dynamic linker: the program must start through the same linker file and
// with this process's library search path, which names the folder given to that linker first.
void startedThroughLinker(const std::filesystem::path& linker,const std::filesystem::path& folder) {
    const auto report=folder/"report";
    setenv("FAKE_HOST_MODE","",1);setenv("FAKE_HOST_REPORT",report.c_str(),1);
    {MakoFG host(picker,"/unused",false);auto context=openContext(host);}
    const auto [file,search]=startedAs(report);
    assert(file==std::filesystem::canonical(linker).string());
    assert(search.starts_with((folder/"lib").string()+":"));
}
// Self-contained AppImages run a game through their own copy of the dynamic linker, which finds the game's graphics
// driver in the AppImage. Another program then finds that driver only when it starts the same way.
void gameLinkers(const char* self,const char* fake) {
#if defined(__x86_64__)
    const auto folder=std::filesystem::temp_directory_path()/("mako-fg-game-linker-"+std::to_string(getpid()));
    std::filesystem::create_directories(folder/"lib");
    const auto report=folder/"report";
    setenv("FAKE_HOST_MODE","",1);setenv("FAKE_HOST_REPORT",report.c_str(),1);
    // A game started normally on the linker the program was built for starts it directly.
    {MakoFG host(picker,"/unused",false);}
    assert(startedAs(report).first==std::filesystem::canonical(fake).string());
    unsetenv("FAKE_HOST_REPORT");
    // A bundled copy shares the system linker's name, so only the mapping tells them apart.
    const auto copy=folder/"lib/ld-linux-x86-64.so.2";
    std::filesystem::copy_file("/lib64/ld-linux-x86-64.so.2",copy);
    std::filesystem::permissions(copy,std::filesystem::perms::owner_all);
    for(const auto& linker:{copy,std::filesystem::path("/lib64/ld-linux-x86-64.so.2")}) {
        std::vector<std::string> command{linker.string(),"--library-path",(folder/"lib").string(),self,fake,"--started-through",
            linker.string(),folder.string()};
        std::vector<char*> arguments;for(auto& part:command)arguments.push_back(part.data());arguments.push_back(nullptr);
        pid_t child{};int status{};
        assert(posix_spawn(&child,arguments[0],nullptr,nullptr,arguments.data(),environ)==0);
        assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    }
    std::filesystem::remove_all(folder);
#else
    static_cast<void>(self);static_cast<void>(fake);
#endif
}
}
int main(int argc,char** argv) {
#if defined(MAKO_TEST_GAME_THREAD_STORAGE)
    gameThreadStorage[0]=1;
#endif
    setenv("MAKO_FG_HOST",argv[1],1);
    unsetenv("MAKO_FG_PACKAGE");
    if(argc==5&&std::string_view(argv[2])=="--started-through") {
        startedThroughLinker(argv[3],argv[4]);
        return 0;
    }
    // Every program these checks start, here or in a test restarted through a linker, shares this shader cache rather
    // than the user's own.
    const auto cache=std::filesystem::temp_directory_path()/("mako-fg-host-tests-cache-"+std::to_string(getpid()));
    setenv("XDG_CACHE_HOME",cache.c_str(),1);
    useContext();
    lostHost();
    outageRecovery();
    hdrDuringOutage();
    driverIdentity();
    lostWhileIdle();
    refusedHosts(argv[1]);
    gameLinkers(std::filesystem::read_symlink("/proc/self/exe").c_str(),argv[1]);
    sharedShaderCache();
    installIdentity(argv[1]);
    leavesNothingBehind();
    std::filesystem::remove_all(cache);
    return 0;
}
