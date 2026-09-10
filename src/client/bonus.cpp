#include <iostream>
#include <string>
#include <cstdlib>
#include <csignal>
#include <cerrno>
#include <vector>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <sys/event.h>
#include <unordered_set>

const char* DEFAULT_HOST = "127.0.0.1";
const int DEFAULT_PORT = 5000;
const int MAX_ATTEMPTS = 8;
const useconds_t RETRY_BASE_USEC = 2000;

std::vector<struct sockaddr_in> parseSourceAddrs(const std::string& arg){
    std::vector<struct sockaddr_in> out;
    size_t start = 0;
    while(start<=arg.size()){
        size_t commaAt=arg.find(',',start);
        std::string item=arg.substr(start,(commaAt==std::string::npos)?std::string::npos:commaAt-start);
        if(!item.empty()){
            struct sockaddr_in sa{};
            sa.sin_family=AF_INET;
            if(inet_pton(AF_INET,item.c_str(),&sa.sin_addr)<=0){
                std::cerr<<"invalid source address: "<<item<<"\n";
                return {};
            }
            out.push_back(sa);
        }
        if(commaAt==std::string::npos)break;
        start=commaAt+1;
    }
    return out;
}



int main(int argc, char* argv[]){
    if (argc < 2 || argc > 5) {
        std::cerr << "Usage: " << argv[0] << " <count> [host] [port] [src-ip,src-ip,...]";
        return 1;
    }

    int cnt = std::atoi(argv[1]);
    if (cnt <= 0) {
        std::cerr << "count must be a positive integer";
        return 1;
    }

    std::string host = (argc >= 3) ? argv[2] : DEFAULT_HOST;
    int port = (argc >= 4) ? std::atoi(argv[3]) : DEFAULT_PORT;
    if (port <= 0) {
        std::cerr << "port must be positive";
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) <= 0) {
        std::cerr << "invalid host address: " << host << "\n";
        return 1;
    }

    std::vector<struct sockaddr_in> srcAddrs;
    if (argc >= 5) {
        srcAddrs = parseSourceAddrs(argv[4]);
        if (srcAddrs.empty()) return 1;
        std::cout << "parsed " << srcAddrs.size()<< " aliases"<< std::endl;
    } else {
        struct sockaddr_in any{};
        any.sin_family = AF_INET;
        any.sin_addr.s_addr = INADDR_ANY;
        srcAddrs.push_back(any);
    }

    std::vector<int> fds;
    fds.reserve(cnt);
    int srcInd=0;
    for(int i=0;i<cnt;i++){
        bool connected=false;
        std::string failedCall="none";
        int failedErrno=0;
        for(int j=0;j<MAX_ATTEMPTS;j++){ //try to bind
            int fd= socket(AF_INET,SOCK_STREAM,0);
            if(fd<0){
                failedCall="socket";
                failedErrno=errno;
                continue;
            }
            struct sockaddr_in src=srcAddrs[srcInd];
            srcInd=(srcInd+1)%srcAddrs.size();
            if(bind(fd,reinterpret_cast<struct sockaddr*>(&src),sizeof(src))<0){
                failedCall="bind";
                failedErrno=errno;
                close(fd);
                continue;
            }
            if(connect(fd,reinterpret_cast<struct sockaddr*>(&addr),sizeof(addr))==0){
                fds.push_back(fd);
                connected=true;
                break;
            }
            failedCall="connect";
            failedErrno=errno;
            close(fd);
            usleep(RETRY_BASE_USEC * (1 << j));
        }
        if(!connected){
            std::cerr<<"failed after "<<MAX_ATTEMPTS<<" attempts at connection "<<(i+1)
                     <<": "<<failedCall<<": "<<std::strerror(failedErrno)<<std::endl;
            break;
        }
    }

    std::cout<<"Established "<<fds.size()<<" / "<<cnt<<" connections"<<std::endl;

    int kq=kqueue();
    if(kq<0){
        perror("kqueue");
        for(int fd:fds) close(fd);
        return 1;
    }

    std::vector<struct kevent> changes;
    changes.reserve(fds.size());
    for (int fd : fds) {
        struct kevent ev;
        EV_SET(&ev, fd, EVFILT_READ, EV_ADD, 0, 0, nullptr);
        changes.push_back(ev);
    }
    if (kevent(kq, changes.data(), changes.size(), nullptr, 0, nullptr) < 0) {
        perror("kevent (register)");
        close(kq);
        for (int fd : fds) close(fd);
        return 1;
    }

    std::unordered_set<int> live(fds.begin(), fds.end());
    std::vector<struct kevent> events(1024);
    while (!live.empty()) {
        int n = kevent(kq, nullptr, 0, events.data(), events.size(), nullptr);
        if (n < 0) {
            if (errno == EINTR) continue;
            perror("kevent (wait)");
            break;
        }

        for (int i = 0; i < n; ++i) {
            const struct kevent& ev = events[i];
            if (ev.flags & (EV_EOF | EV_ERROR)) {
                int fd = static_cast<int>(ev.ident);
                close(fd);
                live.erase(fd);
            }
        }
        if (n > 0) {
            std::cout << live.size() << " still established" << std::endl;
        }
    }

    close(kq);
    for (int fd : live) close(fd);
}