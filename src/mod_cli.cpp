#include "internal/mod_cli.hpp"
#include "retrolab/mod.hpp"
#include "retrolab/core.hpp"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace retro {
namespace {
using Bytes=std::vector<uint8_t>;
Bytes read_file(const char* path,std::size_t limit) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    auto length=file.tellg();
    if(!file||length<=0||uint64_t(length)>limit)
        throw std::runtime_error("Invalid file size or cannot open: "+std::string(path));
    Bytes bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if(!file.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size())))
        throw std::runtime_error("Read failed: "+std::string(path));
    return bytes;
}
void new_file(const char* path,std::span<const uint8_t> bytes) {
    // Exclusive creation (C11): never truncate the original, an existing
    // patched copy or an existing symlink.
    auto* file=std::fopen(path,"wbx");
    if(!file)throw std::runtime_error("Cannot create new file (already exists or inaccessible): "+std::string(path));
    auto written=std::fwrite(bytes.data(),1,bytes.size(),file);
    bool ok=std::fclose(file)==0 && written==bytes.size();
    if(!ok) {
        std::error_code error;std::filesystem::remove(path,error);
        throw std::runtime_error("Write failed: "+std::string(path));
    }
}
PatchFormat format_for(const char* path) {
    auto ext=std::filesystem::path(path).extension().string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
    if(ext==".ips")return PatchFormat::ips;
    if(ext==".bps")return PatchFormat::bps;
    throw std::runtime_error("Patch output must end in .ips or .bps");
}
uint64_t number(std::string_view input) {
    int base=10;
    if(input.starts_with("0x")||input.starts_with("0X")){base=16;input.remove_prefix(2);}
    uint64_t value=0;
    auto [p,error]=std::from_chars(input.data(),input.data()+input.size(),value,base);
    if(error!=std::errc{}||p!=input.data()+input.size())throw std::runtime_error("Invalid number");
    return value;
}
std::size_t offset(std::string_view input) {
    auto value=number(input);
    if(value>=rom_base&&value<rom_base+mod_rom_limit)value-=rom_base;
    if(value>=mod_rom_limit)throw std::runtime_error("ROM offset out of range");
    return std::size_t(value);
}
Bytes hex_bytes(std::string_view input) {
    if(input.empty()||input.size()%2)throw std::runtime_error("Hex bytes require nonempty pairs of digits");
    Bytes out;out.reserve(input.size()/2);
    for(std::size_t i=0;i<input.size();i+=2) {
        unsigned value=0;
        auto [p,error]=std::from_chars(input.data()+i,input.data()+i+2,value,16);
        if(error!=std::errc{}||p!=input.data()+i+2)throw std::runtime_error("Invalid hex byte");
        out.push_back(uint8_t(value));
    }
    return out;
}
void export_session(const ModSession& session,const char* path) {
    auto format=format_for(path);
    auto patch=session.export_patch(format);
    new_file(path,patch);
    std::cout<<"RetroMod: "<<session.changed_bytes()<<" changed bytes, "<<patch.size()<<" patch bytes.\n";
    if(format==PatchFormat::ips)std::cout<<"IPS has no source checksum; verify the cartridge version manually.\n";
    std::cout<<"Original ROM unchanged.\n";
}
} // namespace
std::optional<ModPreviewRequest> run_mod_command(int argc,char** argv) {
    std::string_view command=argc>2?argv[2]:"";
    if(command=="edit"&&argc>=7&&(argc-5)%2==0) {
        ModSession session(read_file(argv[3],mod_rom_limit));
        for(int i=5;i<argc;i+=2) {
            auto bytes=hex_bytes(argv[i+1]);
            session.edit(offset(argv[i]),bytes);
        }
        export_session(session,argv[4]);
        return {};
    }
    if(command=="tile"&&argc==8) {
        ModSession session(read_file(argv[3],mod_rom_limit));
        auto depth=number(argv[6]);
        auto pixels=hex_bytes(argv[7]);
        if((depth!=4&&depth!=8)||pixels.size()!=64)
            throw std::runtime_error("Tile needs 4 or 8 bpp and 64 hex palette indices");
        session.edit_tile(offset(argv[5]),unsigned(depth),std::span<const uint8_t,64>(pixels.data(),64));
        export_session(session,argv[4]);
        return {};
    }
    if(command=="color"&&argc==10) {
        ModSession session(read_file(argv[3],mod_rom_limit));
        auto index=number(argv[6]),r=number(argv[7]),g=number(argv[8]),b=number(argv[9]);
        if(index>=256||r>31||g>31||b>31)throw std::runtime_error("Palette index 0..255; RGB555 channels 0..31");
        session.edit_color(offset(argv[5]),unsigned(index),{uint8_t(r),uint8_t(g),uint8_t(b)});
        export_session(session,argv[4]);
        return {};
    }
    if(command=="diff"&&argc==6) {
        auto source=read_file(argv[3],mod_rom_limit),target=read_file(argv[4],mod_rom_limit);
        auto format=format_for(argv[5]);
        auto patch=create_patch(source,target,format);
        new_file(argv[5],patch);
        std::cout<<"RetroMod: "<<patch.size()<<" patch bytes. Original ROM unchanged.\n";
        if(format==PatchFormat::ips)std::cout<<"IPS has no source checksum; verify the cartridge version manually.\n";
        return {};
    }
    if((command=="apply"&&argc==6)||(command=="preview"&&argc==7&&std::string_view(argv[5])=="--steps")) {
        auto source=read_file(argv[3],mod_rom_limit),patch=read_file(argv[4],mod_patch_limit);
        auto target=apply_patch(source,patch);
        if(detect_patch(patch)==PatchFormat::ips)
            std::cout<<"IPS has no source checksum; verify the cartridge version manually.\n";
        if(command=="preview") {
            auto steps=number(argv[6]);
            if(!steps||steps>1000000)throw std::runtime_error("Steps must be 1..1000000");
            return ModPreviewRequest{std::move(target),steps};
        }
        new_file(argv[5],target);
        std::cout<<"RetroMod: patched copy created. Original ROM unchanged.\n";
        return {};
    }
    throw std::runtime_error(
        "Usage: retrolab mod edit BASE PATCH OFFSET HEX [OFFSET HEX ...]\n"
        "       retrolab mod tile BASE PATCH OFFSET BPP 64_HEX_INDICES\n"
        "       retrolab mod color BASE PATCH PALETTE_OFFSET INDEX R G B\n"
        "       retrolab mod diff BASE MODIFIED PATCH\n"
        "       retrolab mod apply BASE PATCH NEW_ROM\n"
        "       retrolab mod preview BASE PATCH --steps N");
}
} // namespace retro
