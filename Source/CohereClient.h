#pragma once
#include <juce_core/juce_core.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#if JUCE_MAC
#include <crt_externs.h>
#endif

// One child per selected engine. All operations run on the speech thread.
class CohereClient {
    int fd=-1;
    pid_t pid=-1;
    bool transfer(void* data,size_t n,bool writing,const std::atomic<bool>& cancel,double deadline) {
        auto* p=static_cast<char*>(data);
        while(n && !cancel && juce::Time::getMillisecondCounterHiRes()<deadline) {
            pollfd f{fd,static_cast<short>(writing?POLLOUT:POLLIN),0};
            int result=poll(&f,1,50);
            if(result==0 || (result<0 && errno==EINTR)) continue;
            if(result<0) return false;
            int flags=MSG_DONTWAIT;
#if ! JUCE_MAC
            if(writing) flags|=MSG_NOSIGNAL;
#endif
            auto done=writing?send(fd,p,n,flags):recv(fd,p,n,flags);
            if(done<0 && (errno==EINTR || errno==EAGAIN)) continue;
            if(done<=0) return false;
            p+=done;
            n-=static_cast<size_t>(done);
        }
        return n==0;
    }
    juce::var receive(const std::atomic<bool>& cancel,double deadline) {
        uint32_t size=0;
        if(!transfer(&size,4,false,cancel,deadline) || !size || size>1024*1024) return {};
        std::vector<char> data(size);
        if(!transfer(data.data(),size,false,cancel,deadline)) return {};
        return juce::JSON::parse(juce::String::fromUTF8(data.data(),static_cast<int>(size)));
    }
public:
    ~CohereClient() { stop(); }
    void stop() {
        if(fd>=0) { close(fd); fd=-1; }
        if(pid>0) {
            kill(pid,SIGKILL);
            while(waitpid(pid,nullptr,0)<0 && errno==EINTR) {}
            pid=-1;
        }
    }
    bool running() const { return fd>=0; }
    bool start(const juce::File& python,const juce::File& script,const std::atomic<bool>& cancel) {
        stop();
        if(!python.existsAsFile() || !script.existsAsFile()) return false;
        int pair[2];
        if(socketpair(AF_UNIX,SOCK_STREAM,0,pair)) return false;
        fd=pair[0];
#if JUCE_MAC
        int yes=1;
        setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof(yes));
        auto env=*_NSGetEnviron();
#else
        auto env=environ;
#endif
        juce::StringArray args{python.getFullPathName(),"-I","-u",script.getFullPathName()};
        char* argv[5]={};
        for(int i=0;i<4;++i) argv[i]=const_cast<char*>(args[i].toRawUTF8());
        posix_spawn_file_actions_t actions;
        if(posix_spawn_file_actions_init(&actions)) { close(pair[1]); stop(); return false; }
        pid_t child=-1;
        bool failed=posix_spawn_file_actions_addclose(&actions,fd)
            || posix_spawn_file_actions_adddup2(&actions,pair[1],STDIN_FILENO)
            || posix_spawn_file_actions_adddup2(&actions,pair[1],STDOUT_FILENO)
            || (pair[1]>1 && posix_spawn_file_actions_addclose(&actions,pair[1]))
            || posix_spawn(&child,argv[0],&actions,nullptr,argv,env);
        posix_spawn_file_actions_destroy(&actions);
        close(pair[1]);
        if(!failed) pid=child;
        if(failed || !bool(receive(cancel,juce::Time::getMillisecondCounterHiRes()+120000)["ready"])) {
            stop(); return false;
        }
        return true;
    }
    juce::var recognise(const float* samples,int count,const juce::String& language,const std::atomic<bool>& cancel) {
        double deadline=juce::Time::getMillisecondCounterHiRes()+90000;
        uint32_t size=static_cast<uint32_t>(count)*4;
        char header[6];
        std::memcpy(header,&size,4);
        std::memcpy(header+4,language.toRawUTF8(),2);
        if(transfer(header,6,true,cancel,deadline) && transfer(const_cast<float*>(samples),size,true,cancel,deadline)) {
            auto result=receive(cancel,deadline);
            if(result.isArray()) return result;
        }
        stop();
        return {};
    }
};
