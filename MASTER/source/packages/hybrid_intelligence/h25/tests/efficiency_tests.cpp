#include "mtbx/hi/efficiency_policy.hpp"
#include <iostream>
using namespace mtbx::h25::efficiency;
int main(){
    int c=0,f=0;auto ck=[&](bool yes,const char* n){++c;if(!yes){++f;std::cerr<<"FAIL "<<n<<'\n';}};
    const Evidence verified{true,true,true,true,true,true},unverified{true,true,false,false,false,false};
    for(auto d:{Data::Oracle,Data::Manifest,Data::History,Data::License,Data::OwnerWeight,Data::Learning,Data::AudioMaster,Data::VideoMaster}){
        ck(compression(d,Encoding::Identity,{})==Decision::AllowIdentity,"original retained");
        ck(compression(d,Encoding::LosslessArchive,unverified)==Decision::NeedsVerification,"roundtrip required");
        ck(compression(d,Encoding::LosslessArchive,verified)==Decision::AllowVerifiedLosslessCopy,"lossless archive");
        for(auto e:{Encoding::Etc1s,Encoding::UastcZstd,Encoding::Draco,Encoding::Meshopt,Encoding::Opus,Encoding::Av1,Encoding::PackedFp16,Encoding::QuantizedWeights})
            ck(compression(d,e,verified)==Decision::RejectClass,"protected no lossy");
    }
    ck(compression(Data::DataTexture,Encoding::Etc1s,verified)==Decision::RejectClass,"normal data no ETC1S");
    ck(compression(Data::DataTexture,Encoding::UastcZstd,verified)==Decision::AllowValidatedDerivative,"validated data derivative");
    ck(compression(Data::ColorTexture,Encoding::Etc1s,unverified)==Decision::NeedsVerification,"benchmark");
    ck(compression(Data::ColorTexture,Encoding::Etc1s,{})==Decision::RejectOriginalMutation,"no overwrite");
    ck(compression(Data::DerivedModel,Encoding::QuantizedWeights,unverified)==Decision::NeedsPermission,"owner permission");
    ck(compression(Data::DerivedModel,Encoding::QuantizedWeights,verified)==Decision::AllowValidatedDerivative,"validated derivative");
    ck(compression(Data::AudioMaster,Encoding::Flac,verified)==Decision::AllowVerifiedLosslessCopy,"lossless master copy");
    ck(compression(Data::VideoPreview,Encoding::Av1,unverified)==Decision::NeedsVerification,"backend pending");
    ck(compression(Data::Manifest,Encoding::Flac,verified)==Decision::RejectClass,"invalid codec");
    ck(compression(static_cast<Data>(255),Encoding::Identity,verified)==Decision::RejectClass,"unknown class");
    MemoryRequest r{};r.workspace=1000;
    ck(admit(r).status==MemoryStatus::Admitted,"native");
    r.weights=1800000000;r.kv_cache=400000000;r.workspace=400000000;r.sidecar_host=300000000;r.active_weight_banks=1;
    ck(admit(r).status==MemoryStatus::Admitted&&admit(r).total==2900000000ULL,"compact");
    r.active_weight_banks=2;ck(admit(r).status==MemoryStatus::MultipleBanks,"one bank");
    r.active_weight_banks=1;r.kv_cache=1800000000;
    ck(admit(r).status==MemoryStatus::BudgetExceeded,"compact rejected");
    r.advanced_approved=true;r.available_uma=advanced_budget;ck(admit(r).status==MemoryStatus::Admitted,"approved advanced");
    r.available_uma=100;ck(admit(r).status==MemoryStatus::BudgetExceeded,"external reservation");
    r.available_uma=max_uma+1;ck(admit(r).status==MemoryStatus::Invalid,"UMA cap");
    r.available_uma=advanced_budget;r.other_uma=~std::uint64_t{0};ck(admit(r).status==MemoryStatus::BudgetExceeded,"overflow bounded");
    r={};r.kv_cache=1;ck(admit(r).status==MemoryStatus::Invalid,"no model cache");
    BlobReceipt a{},b{};a.sha256[0]=1;b=a;a.bytes=b.bytes=12;a.verified=b.verified=true;
    ck(same_content_candidate(a,b),"dedup candidate");b.verified=false;ck(!same_content_candidate(a,b),"unverified never dedup");
    b=a;b.bytes++;ck(!same_content_candidate(a,b),"length mismatch");b=a;b.sha256[1]=2;ck(!same_content_candidate(a,b),"hash mismatch");
    std::cout<<"Efficiency policy "<<c-f<<"/"<<c<<" checks passed\n";return f?1:0;
}
