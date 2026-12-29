#pragma once
#include "discovery.hpp"
#include "google_protocol.hpp"
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <security.h>
#include <schannel.h>
#include <bcrypt.h>
#pragma comment(lib,"secur32.lib")
#pragma comment(lib,"bcrypt.lib")

namespace google_tv {
inline BYTE* raw(Bytes& b){return reinterpret_cast<BYTE*>(b.data());}
inline Bytes digest(Bytes input){
    Bytes out(32,0);
    require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,raw(input),ULONG(input.size()),raw(out),32)==0);
    return out;
}
inline Bytes hex(const Bytes& data){
    Bytes result;
    for(unsigned char c:data){
        constexpr char digits[]="0123456789abcdef";
        result+=digits[c>>4];result+=digits[c&15];
    }
    return result;
}
struct Certificate {
    PCCERT_CONTEXT value{};
    ~Certificate(){if(value)CertFreeCertificateContext(value);}
    // Polo использует модуль и экспоненту RSA в сетевом порядке без
    // добавочных нулевых байтов ASN.1. Декодирование выполняет Windows.
    Bytes publicParts()const{
        require(value!=nullptr);
        auto& info=value->pCertInfo->SubjectPublicKeyInfo;
        DWORD size=0;
        require(CryptDecodeObjectEx(X509_ASN_ENCODING,RSA_CSP_PUBLICKEYBLOB,info.PublicKey.pbData,
            info.PublicKey.cbData,0,nullptr,nullptr,&size) && size>=sizeof(PUBLICKEYSTRUC)+sizeof(RSAPUBKEY));
        Bytes blob(size,0);
        require(CryptDecodeObjectEx(X509_ASN_ENCODING,RSA_CSP_PUBLICKEYBLOB,info.PublicKey.pbData,
            info.PublicKey.cbData,0,nullptr,raw(blob),&size));
        RSAPUBKEY key{};
        memcpy(&key,blob.data()+sizeof(PUBLICKEYSTRUC),sizeof(key));
        size_t offset=sizeof(PUBLICKEYSTRUC)+sizeof(key);
        require(key.bitlen>=2048 && key.bitlen<=8192 && size==offset+key.bitlen/8);
        Bytes result=blob.substr(offset,key.bitlen/8);
        std::reverse(result.begin(),result.end());
        Bytes exponent;
        for(auto n=key.pubexp;n;n>>=8)exponent.insert(exponent.begin(),char(n));
        return result+exponent;
    }
};

// Ключ клиента хранится на диске только в защищённом профиле DPAPI.
// Временный контейнер текущего пользователя нужен Schannel для взаимной
// аутентификации. При штатном закрытии сеанса контейнер удаляется.
struct Identity {
    HCRYPTPROV provider{};
    HCRYPTKEY key{};
    Certificate cert;
    Text name;
    Identity()=default;
    Identity(const Identity&)=delete;
    ~Identity(){
        if(key)CryptDestroyKey(key);
        if(provider){
            CryptReleaseContext(provider,0);
            HCRYPTPROV tmp{};
            CryptAcquireContextW(&tmp,name.c_str(),MS_ENH_RSA_AES_PROV_W,PROV_RSA_AES,CRYPT_DELETEKEYSET|CRYPT_SILENT);
        }
    }
    void open(const Bytes& saved={}){
        GUID guid{};wchar_t id[40]{};
        require(SUCCEEDED(CoCreateGuid(&guid)) && StringFromGUID2(guid,id,40));
        name=Text(L"JarvisDisplay-")+id;
        require(CryptAcquireContextW(&provider,name.c_str(),MS_ENH_RSA_AES_PROV_W,PROV_RSA_AES,CRYPT_NEWKEYSET|CRYPT_SILENT)!=0);
        CRYPT_KEY_PROV_INFO info{};
        info.pwszContainerName=name.data();
        info.pwszProvName=const_cast<wchar_t*>(MS_ENH_RSA_AES_PROV_W);
        info.dwProvType=PROV_RSA_AES;info.dwKeySpec=AT_KEYEXCHANGE;
        if(!saved.empty()){
            size_t pos=0;auto len=decode(saved,pos);
            require(len && len<saved.size()-pos);
            cert.value=CertCreateCertificateContext(X509_ASN_ENCODING,reinterpret_cast<const BYTE*>(saved.data()+pos),DWORD(len));
            pos+=len;
            require(cert.value && CryptImportKey(provider,reinterpret_cast<const BYTE*>(saved.data()+pos),DWORD(saved.size()-pos),0,0,&key));
            require(CertSetCertificateContextProperty(cert.value,CERT_KEY_PROV_INFO_PROP_ID,0,&info)!=0);
            return;
        }
        require(CryptGenKey(provider,AT_KEYEXCHANGE,(2048u<<16)|CRYPT_EXPORTABLE,&key)!=0);
        BYTE buffer[256];CERT_NAME_BLOB subject{sizeof(buffer),buffer};
        require(CertStrToNameW(X509_ASN_ENCODING,L"CN=Jarvis Display Control",CERT_X500_NAME_STR,nullptr,buffer,&subject.cbData,nullptr)!=0);
        CRYPT_ALGORITHM_IDENTIFIER alg{const_cast<char*>(szOID_RSA_SHA256RSA),{}};
        SYSTEMTIME until{};GetSystemTime(&until);until.wYear+=10;until.wDay=1;
        cert.value=CertCreateSelfSignCertificate(provider,&subject,0,&info,&alg,nullptr,&until,nullptr);
        require(cert.value!=nullptr);
    }
    Bytes serialize(){
        DWORD len=0;
        require(CryptExportKey(key,0,PRIVATEKEYBLOB,0,nullptr,&len)!=0);
        auto c=cert.value;
        Bytes data=number(c->cbCertEncoded);
        data.append(reinterpret_cast<char*>(c->pbCertEncoded),c->cbCertEncoded);
        size_t offset=data.size();data.resize(offset+len);
        require(CryptExportKey(key,0,PRIVATEKEYBLOB,0,raw(data)+offset,&len)!=0);
        return data;
    }
};

struct PinMismatch{};
class Channel {
    webos::Datagram network;
    CredHandle credentials{};
    CtxtHandle context{};
    SecPkgContext_StreamSizes sizes{};
    Bytes encrypted,plain;
    SOCKET socketHandle()const{return network.value;}
    void writeAll(const Bytes& bytes){
        for(size_t offset=0;offset<bytes.size();){
            int n=send(socketHandle(),bytes.data()+offset,int(bytes.size()-offset),0);
            require(n>0);offset+=n;
        }
    }
    void readMore(){
        char buf[16384];
        int n=recv(socketHandle(),buf,sizeof(buf),0);
        require(n>0 && encrypted.size()+n<=131072);
        encrypted.append(buf,n);
    }
    void keep(SecBuffer* buffers,int count){
        for(int i=0;i<count;i++)if(buffers[i].BufferType==SECBUFFER_EXTRA){
            encrypted.erase(0,encrypted.size()-buffers[i].cbBuffer);
            return;
        }
        encrypted.clear();
    }
    // TLS 1.2 с взаимной аутентификацией. Android TV выдаёт собственный
    // сертификат, поэтому доверие устанавливает экранный код Polo, а при
    // повторном входе обязательно сверяем сохранённый ключ до отправки команд.
    void handshake(Identity& client){
        SCHANNEL_CRED options{};
        options.dwVersion=SCHANNEL_CRED_VERSION;options.cCreds=1;
        options.paCred=&client.cert.value;
        options.grbitEnabledProtocols=SP_PROT_TLS1_2_CLIENT;
        options.dwFlags=SCH_CRED_MANUAL_CRED_VALIDATION|SCH_CRED_NO_DEFAULT_CREDS|SCH_USE_STRONG_CRYPTO;
        TimeStamp expiry{};
        require(AcquireCredentialsHandleW(nullptr,const_cast<wchar_t*>(UNISP_NAME_W),SECPKG_CRED_OUTBOUND,
            nullptr,&options,nullptr,nullptr,&credentials,&expiry)==SEC_E_OK);
        constexpr ULONG flags=ISC_REQ_STREAM|ISC_REQ_CONFIDENTIALITY|ISC_REQ_REPLAY_DETECT|
            ISC_REQ_SEQUENCE_DETECT|ISC_REQ_ALLOCATE_MEMORY|ISC_REQ_MANUAL_CRED_VALIDATION;
        for(int attempt=0;;attempt++){
            require(attempt<32);
            SecBuffer input[2]={{ULONG(encrypted.size()),SECBUFFER_TOKEN,encrypted.data()},{}};
            SecBuffer output{0,SECBUFFER_TOKEN,nullptr};
            SecBufferDesc in{SECBUFFER_VERSION,2,input},out{SECBUFFER_VERSION,1,&output};
            ULONG result{};
            auto status=InitializeSecurityContextW(&credentials,attempt?&context:nullptr,nullptr,flags,0,
                SECURITY_NATIVE_DREP,attempt?&in:nullptr,0,&context,&out,&result,&expiry);
            if(output.pvBuffer){
                Bytes token(static_cast<char*>(output.pvBuffer),output.cbBuffer);
                FreeContextBuffer(output.pvBuffer);writeAll(token);
            }
            if(status==SEC_E_INCOMPLETE_MESSAGE){readMore();continue;}
            require(status==SEC_I_CONTINUE_NEEDED || status==SEC_E_OK);
            keep(input,2);
            if(status==SEC_E_OK)break;
            if(encrypted.empty())readMore();
        }
        Certificate peer;
        require(QueryContextAttributesW(&context,SECPKG_ATTR_REMOTE_CERT_CONTEXT,&peer.value)==SEC_E_OK);
        server=peer.publicParts();
        require(QueryContextAttributesW(&context,SECPKG_ATTR_STREAM_SIZES,&sizes)==SEC_E_OK);
    }
public:
    Bytes server;
    Channel(){SecInvalidateHandle(&context);SecInvalidateHandle(&credentials);}
    Channel(const Channel&)=delete;
    ~Channel(){
        if(SecIsValidHandle(&context))DeleteSecurityContext(&context);
        if(SecIsValidHandle(&credentials))FreeCredentialsHandle(&credentials);
    }
    void open(const Text& ip,Identity& client,const Bytes& pin){
        require(webos::localAddress(ip) && (pin.empty() || pin.size()==32));
        closesocket(network.value);
        network.value=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        auto s=socketHandle();require(s!=INVALID_SOCKET);
        sockaddr_in host{};host.sin_family=AF_INET;
        host.sin_port=htons(pin.empty()?6467:6466);
        require(InetPtonW(AF_INET,ip.c_str(),&host.sin_addr)==1);
        ULONG mode=1;require(!ioctlsocket(s,FIONBIO,&mode));
        if(connect(s,reinterpret_cast<sockaddr*>(&host),sizeof(host))){
            require(WSAGetLastError()==WSAEWOULDBLOCK);
            WSAPOLLFD poller{s,POLLWRNORM,0};
            require(WSAPoll(&poller,1,2000)>0 && (poller.revents&POLLWRNORM));
        }
        mode=0;require(!ioctlsocket(s,FIONBIO,&mode));
        DWORD limit=3000;
        for(int option:{SO_SNDTIMEO,SO_RCVTIMEO})
            require(!setsockopt(s,SOL_SOCKET,option,reinterpret_cast<char*>(&limit),sizeof(limit)));
        handshake(client);
        if(!pin.empty() && pin!=digest(server))throw PinMismatch{};
    }
    void sendFrame(const Bytes& data){
        Bytes body=number(data.size())+data;
        require(body.size()<=sizes.cbMaximumMessage);
        Bytes head(sizes.cbHeader,0),tail(sizes.cbTrailer,0);
        SecBuffer parts[4]={{ULONG(head.size()),SECBUFFER_STREAM_HEADER,head.data()},
            {ULONG(body.size()),SECBUFFER_DATA,body.data()},{ULONG(tail.size()),SECBUFFER_STREAM_TRAILER,tail.data()},{}};
        SecBufferDesc desc{SECBUFFER_VERSION,4,parts};
        require(EncryptMessage(&context,0,&desc,0)==SEC_E_OK);
        writeAll(head.substr(0,parts[0].cbBuffer)+body+tail.substr(0,parts[2].cbBuffer));
    }
    // Один пакет может пересекать границу TLS-записи. Неполные сообщения
    // сохраняются до следующего опроса без блокировки потока интерфейса.
    std::optional<Message> poll(int timeout){
        for(;;){
            for(size_t i=0;i<plain.size();i++){
                require(i<3);
                if((plain[i]&128)==0){
                    size_t pos=0;auto size=decode(plain,pos);require(size>0 && size<=65536);
                    if(plain.size()<pos+size)break;
                    Message msg{plain.substr(pos,size)};plain.erase(0,pos+size);return msg;
                }
            }
            SecBuffer parts[4]={{ULONG(encrypted.size()),SECBUFFER_DATA,encrypted.data()},{},{},{}};
            SecBufferDesc desc{SECBUFFER_VERSION,4,parts};
            auto status=encrypted.empty()?SEC_E_INCOMPLETE_MESSAGE:DecryptMessage(&context,&desc,0,nullptr);
            if(status==SEC_E_INCOMPLETE_MESSAGE){
                WSAPOLLFD p{socketHandle(),POLLRDNORM,0};
                auto ready=WSAPoll(&p,1,timeout);require(ready>=0);
                if(!ready)return {};
                readMore();timeout=0;continue;
            }
            require(status==SEC_E_OK);
            for(auto& part:parts)if(part.BufferType==SECBUFFER_DATA && part.cbBuffer)
                plain.append(static_cast<char*>(part.pvBuffer),part.cbBuffer);
            keep(parts,4);
        }
    }
};
}
