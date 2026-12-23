#include "PairJSON.hpp"
#include <algorithm>
#include <stdexcept>
#include <set>
namespace fwc {
namespace {
template<class T> T field(matjson::Value const& j, char const* key) {
    auto r=j[key].as<T>();
    if(!r) throw std::runtime_error(std::string("Invalid or missing field: ")+key);
    return r.unwrap();
}
matjson::Value integers(std::vector<int> const& values){
    auto array=matjson::Value::array();for(int value:values)array.push(value);return array;
}
std::vector<int> integers(matjson::Value const& j,char const* key){
    auto array=j[key].asArray();if(!array)throw std::runtime_error(std::string("Invalid or missing array: ")+key);
    std::vector<int> values;
    for(auto const& item:array.unwrap()){auto value=item.as<int>();if(!value)throw std::runtime_error(std::string("Invalid integer in ")+key);values.push_back(value.unwrap());}
    return values;
}
}
matjson::Value eventRef(Macro const& macro,std::optional<std::size_t> index){
    if(!index)return matjson::Value(nullptr);
    auto const& e=macro.inputs.at(*index);
    return matjson::makeObject({{"index",*index},{"frame",e.frame},{"down",e.down},{"player2",e.player2},{"button",e.button}});
}
matjson::Value encodePair(InputPair const& pair,Macro const& macro){
    return matjson::makeObject({{"c1",eventRef(macro,pair.first)},{"c2",eventRef(macro,pair.second)},{"c3",eventRef(macro,pair.third)},{"horizon-frame",pair.until}});
}
matjson::Value encodePairResult(PairMeasurement const& result,Macro const& macro){
    auto j=encodePair(result.pair,macro);
    j["R"]=integers(result.r);j["f1"]=result.value.f1;j["f2"]=result.value.f2;
    j["selected-l"]=result.value.left;j["selected-r"]=result.value.right;
    j["source-run"]=result.sourceRun;
    j["x-fast-mask"]=integers(result.xMask);j["y-fast-mask"]=integers(result.yMask);
    j["baseline-verified"]=result.baselineVerified;
    auto rows=matjson::Value::array();
    for(auto const& row:result.rows){
        auto value=matjson::makeObject({{"x",row.x},{"anchor-y",row.anchor?matjson::Value(*row.anchor):matjson::Value(nullptr)},{"left-y",row.left},{"right-y",row.right},{"outcomes",integers(row.outcomes)}});
        rows.push(value);
    }
    j["row-tests"]=rows;
    return j;
}
PairMeasurement decodePair(matjson::Value const& j,Macro const& macro,int radius,std::vector<Bounds> const& bounds,int algorithm){
    auto ref=[&](char const* key)->std::optional<std::size_t>{
        auto const& value=j[key];
        // matjson's default Value is {}, not null. Older FWC writers used
        // that default for virtual successors; read it as the same sentinel.
        if(value.isNull()||(value.isObject()&&value.size()==0))return {};
        auto i=field<std::size_t>(j[key],"index");auto const& e=macro.inputs.at(i);
        if(field<Frame>(j[key],"frame")!=e.frame||field<bool>(j[key],"down")!=e.down||field<bool>(j[key],"player2")!=e.player2||field<int>(j[key],"button")!=e.button)throw std::runtime_error("Accurate pair event mismatch");
        if(!bounds[i].effective)throw std::runtime_error("Accurate pair contains an ineffective input");
        return i;
    };
    PairMeasurement p;auto first=ref("c1");if(!first)throw std::runtime_error("Missing accurate c1");
    p.pair={*first,ref("c2"),ref("c3"),field<Frame>(j,"horizon-frame")};
    if((p.pair.second&&*p.pair.second<=*first)||(p.pair.third&&(!p.pair.second||*p.pair.third<=*p.pair.second))||p.pair.until!=(p.pair.third?macro.inputs[*p.pair.third].frame:macro.last))throw std::runtime_error("Invalid accurate pair order/horizon");
    p.r=integers(j,"R");p.value=accurateCalc(p.r,radius);
    p.sourceRun=field<std::string>(j,"source-run");
    p.xMask=integers(j,"x-fast-mask");p.yMask=integers(j,"y-fast-mask");
    auto verified=j["baseline-verified"].as<bool>();p.baselineVerified=verified&&verified.unwrap();
    if(p.value!=AccurateCalc{field<int>(j,"f1"),field<int>(j,"f2"),field<int>(j,"selected-l"),field<int>(j,"selected-r")})throw std::runtime_error("Accurate calc(R) mismatch");
    auto checkMask=[&](std::vector<int> const& mask,std::size_t index){
        if(mask.size()!=p.r.size())throw std::runtime_error("Invalid accurate fast mask size");
        for(int f=-radius;f<=radius;++f){int bit=mask[f+radius];if((bit!=0&&bit!=1)||((f<bounds[index].lo||f>bounds[index].hi)&&bit))throw std::runtime_error("Invalid accurate fast mask bounds");}
    };
    checkMask(p.xMask,*first);
    if(p.pair.second)checkMask(p.yMask,*p.pair.second);else if(!p.yMask.empty())throw std::runtime_error("Virtual input must have an empty fast mask");
    int ymax=p.pair.second?(algorithm>=4?bounds[*p.pair.second].hi-bounds[*p.pair.second].lo+1:std::count(p.yMask.begin(),p.yMask.end(),1)):2*radius+1;
    for(int x=-radius;x<=radius;++x)if((!p.xMask[x+radius]&&p.r[x+radius]!=0)||p.r[x+radius]>ymax)throw std::runtime_error("Accurate counts exceed fast domains");
    if(algorithm>=4){
        auto rows=j["row-tests"].asArray();if(!rows)throw std::runtime_error("Missing conditional row tests");
        std::set<int> seen;
        for(auto const& value:rows.unwrap()){
            PairMeasurement::Row row;row.x=field<int>(value,"x");
            if(!p.pair.second||row.x < -radius||row.x>radius||!p.xMask[row.x+radius]||!seen.insert(row.x).second)throw std::runtime_error("Invalid conditional row x");
            if(!value["anchor-y"].isNull())row.anchor=field<int>(value,"anchor-y");
            row.left=field<int>(value,"left-y");row.right=field<int>(value,"right-y");row.outcomes=integers(value,"outcomes");
            auto const& b=bounds[*p.pair.second];
            if(row.outcomes.size()!=p.r.size())throw std::runtime_error("Invalid conditional row dimensions");
            if(row.anchor){
                if(row.left<b.lo||row.right>b.hi||row.left>*row.anchor||row.right<*row.anchor||*row.anchor-row.left>radius||row.right-*row.anchor>radius||p.r[row.x+radius]!=row.right-row.left+1)throw std::runtime_error("Conditional window/count mismatch");
            }else if(row.left!=0||row.right!=-1||p.r[row.x+radius]!=0)throw std::runtime_error("Dead conditional row has nonzero width");
            for(int y=-radius;y<=radius;++y){
                int outcome=row.outcomes[y+radius];bool legal=y>=b.lo&&y<=b.hi;
                if((!legal&&outcome!=Outside)||(legal&&outcome!=Unknown&&outcome!=Dead&&outcome!=Alive))throw std::runtime_error("Invalid conditional row observation");
                bool inside=row.anchor&&y>=row.left&&y<=row.right;
                if((inside&&outcome!=Alive)||(!inside&&outcome==Alive)||(!row.anchor&&legal&&outcome!=Dead))throw std::runtime_error("Conditional row observations disagree with R");
            }
            p.rows.push_back(std::move(row));
        }
        int expected=p.pair.second?std::count(p.xMask.begin(),p.xMask.end(),1):0;
        if(int(seen.size())!=expected)throw std::runtime_error("Missing completed conditional rows");
        if(!p.pair.second)for(int count:p.r)if(count!=0&&count!=2*radius+1)throw std::runtime_error("Invalid virtual conditional count");
    }
    return p;
}
}
