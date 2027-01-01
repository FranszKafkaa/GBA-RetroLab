#include "retrolab/mod.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace retro {
namespace {
using Bytes=std::vector<uint8_t>;
using View=std::span<const uint8_t>;
constexpr std::size_t ips_limit=0x1000000;
constexpr uint32_t ips_eof=0x454f46;

void valid_rom(View rom) {
    if(rom.empty()||rom.size()>mod_rom_limit)throw std::runtime_error("ROM must be 1 byte to 32 MiB");
}
void same_size(View source,View target) {
    valid_rom(source);
    if(source.size()!=target.size())throw std::runtime_error("RetroMod currently requires same-size ROMs");
}
bool magic(View patch,std::string_view header) {
    return patch.size()>=header.size()&&std::equal(header.begin(),header.end(),patch.begin());
}
struct Reader {
    View bytes;
    std::size_t pos{};
    View take(std::size_t n) {
        if(n>bytes.size()-pos)throw std::runtime_error("Truncated patch");
        auto result=bytes.subspan(pos,n);pos+=n;return result;
    }
    uint8_t byte(){return take(1)[0];}
    uint32_t big(unsigned n) {
        uint32_t result=0;
        for(auto b:take(n))result=(result<<8)|b;
        return result;
    }
    uint32_t little32() {
        auto b=take(4);
        return uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16)|(uint32_t(b[3])<<24);
    }
    // BPS's bijective base-128 representation, with checked arithmetic.
    uint64_t number() {
        constexpr auto max=std::numeric_limits<uint64_t>::max();
        uint64_t value=0,scale=1;
        for(;;) {
            auto b=byte();
            uint64_t digit=b&127;
            if(digit>(max-value)/scale)throw std::runtime_error("BPS number overflow");
            value+=digit*scale;
            if(b&128)return value;
            if(scale>max/128)throw std::runtime_error("BPS number overflow");
            scale*=128;
            if(scale>max-value)throw std::runtime_error("BPS number overflow");
            value+=scale;
        }
    }
};
void append_big(Bytes& out,uint32_t n,unsigned count) {
    for(unsigned i=count;i>0;--i)out.push_back(uint8_t(n>>(8*(i-1))));
}
void append_little32(Bytes& out,uint32_t n) {
    for(unsigned i=0;i<4;++i)out.push_back(uint8_t(n>>(8*i)));
}
void append_number(Bytes& out,uint64_t value) {
    while(value>=128) {
        out.push_back(uint8_t(value%128));
        value=value/128-1;
    }
    out.push_back(uint8_t(value)|128);
}
constexpr auto crc_table=[] {
    std::array<uint32_t,256> table{};
    for(uint32_t i=0;i<table.size();++i) {
        auto n=i;
        for(unsigned bit=0;bit<8;++bit)n=(n>>1)^((n&1)?0xedb88320u:0u);
        table[i]=n;
    }
    return table;
}();
uint32_t crc32(View bytes) {
    uint32_t result=0xffffffffu;
    for(auto b:bytes)result=crc_table[(result^b)&255]^(result>>8);
    return result^0xffffffffu;
}
void check_range(std::size_t size,uint64_t offset,uint64_t length) {
    if(offset>size||length>size-offset)throw std::runtime_error("Patch range outside ROM");
}

Bytes make_ips(View source,View target) {
    Bytes patch{'P','A','T','C','H'};
    std::size_t i=0;
    while(i<source.size()) {
        if(source[i]==target[i]){++i;continue;}
        if(i>=ips_limit)throw std::runtime_error("IPS offset exceeds 16 MiB; use BPS");
        // The byte sequence EOF cannot be a record offset. Include the
        // preceding target byte if necessary to preserve wire compatibility.
        auto start=i==ips_eof?i-1:i;
        while(i<source.size()&&source[i]!=target[i]&&i-start<65535&&i<ips_limit)++i;
        auto length=i-start;
        append_big(patch,uint32_t(start),3);append_big(patch,uint32_t(length),2);
        patch.insert(patch.end(),target.begin()+start,target.begin()+i);
    }
    patch.insert(patch.end(),{'E','O','F'});
    return patch;
}
Bytes read_ips(View source,View patch) {
    Reader reader{patch};reader.take(5);
    Bytes target(source.begin(),source.end());
    for(;;) {
        auto offset=reader.big(3);
        if(offset==ips_eof) {
            // Optional IPS truncation extension is accepted only if it
            // leaves the cartridge size unchanged.
            if(reader.pos!=patch.size()) {
                if(patch.size()-reader.pos!=3||reader.big(3)!=source.size())
                    throw std::runtime_error("IPS resize/trailing bytes unsupported");
            }
            return target;
        }
        auto length=reader.big(2);
        if(length) {
            check_range(std::min(source.size(),ips_limit),offset,length);
            auto data=reader.take(length);
            std::copy(data.begin(),data.end(),target.begin()+offset);
        } else {
            length=reader.big(2);
            if(!length)throw std::runtime_error("Empty IPS RLE");
            check_range(std::min(source.size(),ips_limit),offset,length);
            std::fill_n(target.begin()+offset,length,reader.byte());
        }
    }
}

Bytes make_bps(View source,View target) {
    Bytes patch{'B','P','S','1'};
    append_number(patch,source.size());append_number(patch,target.size());
    append_number(patch,0); // no metadata
    for(std::size_t start=0;start<target.size();) {
        bool identical=source[start]==target[start];
        auto end=start+1;
        while(end<target.size()&&(source[end]==target[end])==identical)++end;
        // SourceRead for unchanged spans, TargetRead for changed spans.
        // No original ROM bytes are embedded for SourceRead.
        append_number(patch,(uint64_t(end-start-1)<<2)|(identical?0u:1u));
        if(!identical)patch.insert(patch.end(),target.begin()+start,target.begin()+end);
        start=end;
    }
    append_little32(patch,crc32(source));append_little32(patch,crc32(target));
    append_little32(patch,crc32(patch));
    return patch;
}
std::size_t relative(Reader& reader,std::size_t pos,std::size_t size) {
    auto n=reader.number(),distance=n>>1;
    if(n&1) {
        if(distance>pos)throw std::runtime_error("BPS negative relative offset");
        return pos-std::size_t(distance);
    }
    if(pos>size||distance>size-pos)throw std::runtime_error("BPS relative offset outside ROM");
    return pos+std::size_t(distance);
}
Bytes read_bps(View source,View patch) {
    if(patch.size()<19)throw std::runtime_error("Truncated BPS header/footer");
    Reader footer{patch.last(12)};
    auto source_crc=footer.little32(),target_crc=footer.little32(),patch_crc=footer.little32();
    if(crc32(patch.first(patch.size()-4))!=patch_crc)throw std::runtime_error("BPS patch CRC mismatch");
    if(crc32(source)!=source_crc)throw std::runtime_error("BPS source CRC mismatch");
    Reader reader{patch.first(patch.size()-12)};reader.take(4);
    auto source_size=reader.number(),target_size=reader.number(),metadata=reader.number();
    if(source_size!=source.size()||target_size!=source.size())
        throw std::runtime_error("BPS source size mismatch or resize unsupported");
    if(metadata>reader.bytes.size()-reader.pos)throw std::runtime_error("Truncated BPS metadata");
    reader.take(std::size_t(metadata));
    Bytes target;target.reserve(source.size());
    std::size_t source_relative=0,target_relative=0;
    while(reader.pos<reader.bytes.size()) {
        auto action=reader.number(),length=(action>>2)+1;
        check_range(source.size(),target.size(),length);
        const auto count=std::size_t(length);
        switch(action&3) {
        case 0: {
            auto start=target.size();
            target.insert(target.end(),source.begin()+start,source.begin()+start+count);
            break;
        }
        case 1: {
            auto literal=reader.take(count);
            target.insert(target.end(),literal.begin(),literal.end());
            break;
        }
        case 2:
            source_relative=relative(reader,source_relative,source.size());
            check_range(source.size(),source_relative,count);
            target.insert(target.end(),source.begin()+source_relative,source.begin()+source_relative+count);
            source_relative+=count;
            break;
        case 3:
            target_relative=relative(reader,target_relative,target.size());
            if(target_relative>=target.size())throw std::runtime_error("BPS TargetCopy refers to unwritten byte");
            // Intentional overlapping copy: subsequent bytes may reference
            // bytes appended earlier in this same action.
            for(std::size_t n=0;n<count;++n) {
                uint8_t byte=target[target_relative++];
                target.push_back(byte);
            }
            break;
        }
    }
    if(target.size()!=source.size()||crc32(target)!=target_crc)
        throw std::runtime_error("BPS target size/CRC mismatch");
    return target;
}
} // namespace
PatchFormat detect_patch(View patch) {
    if(patch.size()>mod_patch_limit)throw std::runtime_error("Patch too large");
    if(magic(patch,"PATCH"))return PatchFormat::ips;
    if(magic(patch,"BPS1"))return PatchFormat::bps;
    throw std::runtime_error("Unknown patch format; expected IPS or BPS");
}
Bytes create_patch(View source,View target,PatchFormat format) {
    same_size(source,target);
    switch(format) {
    case PatchFormat::ips:return make_ips(source,target);
    case PatchFormat::bps:return make_bps(source,target);
    }
    throw std::runtime_error("Unknown patch format");
}
Bytes apply_patch(View source,View patch) {
    valid_rom(source);
    return detect_patch(patch)==PatchFormat::ips?read_ips(source,patch):read_bps(source,patch);
}
} // namespace retro
