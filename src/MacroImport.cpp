#include "MacroImport.hpp"
#include "MacroJSON.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace fwc {
namespace {
constexpr std::size_t MaxInputs=2'000'000;
constexpr Frame MaxFrame=1'000'000'000;

class Reader {
    std::string_view m_remaining;
public:
    explicit Reader(std::string_view bytes):m_remaining(bytes){}
    std::size_t remaining() const{return m_remaining.size();}
    std::string_view take(std::uint64_t size){
        if(size>remaining())throw std::runtime_error("Truncated replay file");
        auto bytes=m_remaining.substr(0,static_cast<std::size_t>(size));
        m_remaining.remove_prefix(bytes.size());
        return bytes;
    }
    unsigned byte(){return static_cast<unsigned char>(take(1).front());}
    std::uint64_t bigEndian(unsigned count){
        std::uint64_t value=0;
        for(unsigned char part:take(count))value=(value<<8)|part;
        return value;
    }
    std::uint64_t varint(){
        std::uint64_t value=0;
        for(unsigned shift=0;shift<64;shift+=7){
            auto part=byte();
            if(shift==63&&part>1)break;
            value|=std::uint64_t(part&0x7f)<<shift;
            if(!(part&0x80))return value;
        }
        throw std::runtime_error("GDR2 integer exceeds 64 bits");
    }
    bool flag(){
        auto value=byte();
        if(value>1)throw std::runtime_error("Invalid GDR2 flag");
        return value!=0;
    }
    double float32(){return std::bit_cast<float>(static_cast<std::uint32_t>(bigEndian(4)));}
    double float64(){return std::bit_cast<double>(bigEndian(8));}
    std::string string(std::uint64_t size){return std::string(take(size));}
    std::string gdrString(){return string(varint());}
};

// GDR1's binary representation is a MessagePack object with the same schema
// as its JSON form. Check sizes before traversing containers or extensions.
matjson::Value msgpack(Reader& reader,unsigned depth=0){
    if(depth>=32)throw std::runtime_error("MessagePack replay is nested too deeply");
    auto array=[&](std::uint64_t count){
        if(count>reader.remaining()||count>MaxInputs)throw std::runtime_error("Invalid replay array size");
        auto result=matjson::Value::array();
        for(std::uint64_t i=0;i<count;++i)result.push(msgpack(reader,depth+1));
        return result;
    };
    auto object=[&](std::uint64_t count){
        if(count>reader.remaining()/2||count>MaxInputs)throw std::runtime_error("Invalid replay object size");
        auto result=matjson::makeObject({});
        for(std::uint64_t i=0;i<count;++i){
            auto key=msgpack(reader,depth+1).as<std::string>();
            if(!key)throw std::runtime_error("Expected a string key in the replay");
            if(result.contains(key.unwrap()))throw std::runtime_error("Duplicate field in the replay");
            result[key.unwrap()]=msgpack(reader,depth+1);
        }
        return result;
    };
    auto tag=reader.byte();
    if(tag<0x80)return int(tag);
    if(tag<0x90)return object(tag&15);
    if(tag<0xa0)return array(tag&15);
    if(tag<0xc0)return reader.string(tag&31);
    if(tag>=0xe0)return int(tag)-256;
    switch(tag){
        case 0xc0:return nullptr;
        case 0xc2:return false;
        case 0xc3:return true;
        case 0xca:return reader.float32();
        case 0xcb:return reader.float64();
        case 0xcc:case 0xcd:case 0xce:case 0xcf:
            return reader.bigEndian(1u<<(tag-0xcc));
        case 0xd0:return int(std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(reader.bigEndian(1))));
        case 0xd1:return int(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(reader.bigEndian(2))));
        case 0xd2:return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(reader.bigEndian(4)));
        case 0xd3:return std::bit_cast<std::int64_t>(reader.bigEndian(8));
        case 0xd9:case 0xda:case 0xdb:return reader.string(reader.bigEndian(1u<<(tag-0xd9)));
        case 0xdc:return array(reader.bigEndian(2));
        case 0xdd:return array(reader.bigEndian(4));
        case 0xde:return object(reader.bigEndian(2));
        case 0xdf:return object(reader.bigEndian(4));
        case 0xc4:case 0xc5:case 0xc6:
            reader.take(reader.bigEndian(1u<<(tag-0xc4)));return nullptr;
        case 0xc7:case 0xc8:case 0xc9:
            reader.take(reader.bigEndian(1u<<(tag-0xc7))+1);return nullptr;
        case 0xd4:case 0xd5:case 0xd6:case 0xd7:case 0xd8:
            reader.take((1u<<(tag-0xd4))+1);return nullptr;
        default:throw std::runtime_error("Unsupported MessagePack token in replay");
    }
}
template<class T> T field(matjson::Value const& object,char const* key){
    auto value=object[key].as<T>();
    if(!value)throw std::runtime_error(std::string("Missing or invalid replay field: ")+key);
    return value.unwrap();
}

struct ForeignReplay {
    std::vector<Input> inputs;
    double tps=240,duration=0;
};
ForeignReplay gdr1(matjson::Value const& data){
    auto array=data["inputs"].asArray();
    if(!array||array.unwrap().size()>MaxInputs)throw std::runtime_error("Missing or invalid GDR input list");
    ForeignReplay replay;
    if(data.contains("framerate"))replay.tps=field<double>(data,"framerate");
    if(data.contains("duration"))replay.duration=field<double>(data,"duration");
    replay.inputs.reserve(array.unwrap().size());
    for(auto const& row:array.unwrap()){
        Input input;
        input.frame=field<Frame>(row,"frame");input.button=field<int>(row,"btn");
        input.player2=field<bool>(row,"2p");input.down=field<bool>(row,"down");
        replay.inputs.push_back(input);
    }
    return replay;
}
ForeignReplay gdr2(Reader& reader){
    reader.take(3);
    if(reader.varint()!=2)throw std::runtime_error("Unsupported GDR2 version");
    bool inputExtensions=!reader.gdrString().empty();
    reader.gdrString();reader.gdrString(); // author and description
    ForeignReplay replay;
    replay.duration=reader.float32();
    reader.varint(); // game version
    replay.tps=reader.float64();
    reader.varint();reader.varint();reader.flag(); // seed, coins, LDM
    bool platformer=reader.flag();
    reader.gdrString();reader.varint(); // bot name and version
    reader.varint();reader.gdrString(); // level ID and name
    reader.take(reader.varint()); // replay extension
    if(reader.varint()!=0)throw std::runtime_error("GDR2 replays with recorded deaths cannot be played as a single native run");
    auto count=reader.varint(),p1=reader.varint();
    if(count>MaxInputs||count>reader.remaining()||p1>count)throw std::runtime_error("Invalid GDR2 input count");
    replay.inputs.reserve(static_cast<std::size_t>(count));
    std::uint64_t frame=0;
    for(std::uint64_t i=0;i<count;++i){
        if(i==p1)frame=0;
        auto packed=reader.varint();
        auto delta=packed>>(platformer?3:1);
        if(delta>std::uint64_t(MaxFrame)-frame)throw std::runtime_error("GDR2 input frame is out of range");
        frame+=delta;
        Input input;
        input.frame=static_cast<Frame>(frame);
        input.down=(packed&1)!=0;
        input.button=platformer?int((packed>>1)&3):1;
        input.player2=i>=p1;
        replay.inputs.push_back(input);
        if(inputExtensions)reader.take(reader.varint());
    }
    if(reader.remaining())throw std::runtime_error("Unexpected data after the GDR2 inputs");
    return replay;
}
Macro convert(ForeignReplay replay,std::string name,std::string level){
    if(!std::isfinite(replay.tps)||replay.tps<=0)throw std::runtime_error("Invalid replay TPS");
    if(!std::isfinite(replay.duration)||replay.duration<0||replay.duration*TPS>MaxFrame)
        throw std::runtime_error("Invalid replay duration");
    if(replay.inputs.empty())throw std::runtime_error("The replay has no inputs");
    std::stable_sort(replay.inputs.begin(),replay.inputs.end(),[](auto const& a,auto const& b){return a.frame<b.frame;});
    for(auto& input:replay.inputs){
        if(input.frame<0||input.frame>MaxFrame)throw std::runtime_error("Imported input frame is out of range");
        // GDR playback polls native progress after it advances and the button
        // queue drains. Native tick 1 is still FWC's elapsed-time boundary 0.
        double frame=static_cast<double>(std::max<Frame>(0,input.frame-1))*TPS/replay.tps;
        if(frame>=MaxFrame-.5)throw std::runtime_error("Imported input frame is out of range");
        input.frame=std::llround(frame);
        input.nativePlayer1=!input.player2;
        input.phase=InputPhase::QueueEnd;
    }
    Macro macro;
    macro.name=std::move(name);macro.level=std::move(level);
    macro.last=std::max<Frame>(replay.inputs.back().frame+1,std::llround(replay.duration*TPS));
    macro.inputs=std::move(replay.inputs);
    if(auto error=validate(macro);!error.empty())throw std::runtime_error(error);
    return macro;
}
}

Macro decodeMacroImport(std::string_view bytes,std::string name,std::string level){
    if(bytes.starts_with("GDR")){
        Reader reader(bytes);
        return convert(gdr2(reader),std::move(name),std::move(level));
    }
    if(bytes.starts_with("\xef\xbb\xbf"))bytes.remove_prefix(3);
    auto first=bytes.find_first_not_of(" \t\r\n");
    if(first==std::string_view::npos)throw std::runtime_error("Empty macro file");
    matjson::Value data;
    if(bytes[first]=='{'){
        auto parsed=matjson::parse(bytes);
        if(!parsed)throw std::runtime_error("Invalid macro JSON");
        data=std::move(parsed.unwrap());
        auto format=data["format"].asString();
        if(format&&format.unwrap()=="installb.fwmacro")return decodeMacro(data);
    }else{
        Reader reader(bytes);
        data=msgpack(reader);
        if(reader.remaining())throw std::runtime_error("Unexpected data after the MessagePack replay");
    }
    return convert(gdr1(data),std::move(name),std::move(level));
}
}
