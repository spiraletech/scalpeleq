#pragma once
namespace excalibur::routing {
constexpr int storage(int legacyDomain,int domain) noexcept {
    if(legacyDomain<0||legacyDomain>2||domain<0||domain>2)return -1;
    if(domain==legacyDomain)return 0;
    return 1+domain-(domain>legacyDomain?1:0);
}
constexpr int domain(int legacyDomain,int bank) noexcept {
    if(legacyDomain<0||legacyDomain>2||bank<0||bank>2)return -1;
    if(bank==0)return legacyDomain;
    const int n=bank-1;
    return n>=legacyDomain?n+1:n;
}
constexpr int migrate(int bandDomain,int oldChannel,double signedGain) noexcept {
    return signedGain!=0.0||bandDomain!=0?bandDomain:oldChannel;
}
constexpr int engineSlot(int slot,int domain) noexcept {return slot*3+domain;}
// R13 memory indices preserve all three existing physical banks.
// MASTER is a new logical domain, not a new physical M/S channel.
constexpr int masterDomain=3, polyDomains=4;
constexpr int polyStorage(int legacyDomain,int logicalDomain) noexcept {
    if(legacyDomain<0||legacyDomain>2)return -1;
    return logicalDomain==masterDomain?3:storage(legacyDomain,logicalDomain);
}
constexpr int polyDomain(int legacyDomain,int bank) noexcept {
    if(legacyDomain<0||legacyDomain>2)return -1;
    return bank==3?masterDomain:domain(legacyDomain,bank);
}
constexpr bool parked(double hz,double low,double high,double sr) noexcept {
    return !(hz>=low&&hz<=high&&hz>=20.0&&hz<=20000.0&&hz<=sr*.45);
}
}
