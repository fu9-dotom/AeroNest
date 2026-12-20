#pragma once
// Pure protocol and transaction logic. This module never opens a filesystem item.
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace desktop_position_protocol {
// Separate defensive JSON byte budgets from the number of desktop entries.
constexpr std::size_t MaxBytes=262144,MaxIdBytes=4096;
constexpr std::size_t WorkspaceBytes=64u*1024u*1024u;
constexpr int CoordinateLimit=1000000;
struct Point {int x=0,y=0;};
inline bool operator==(Point a,Point b){return a.x==b.x&&a.y==b.y;}
inline bool operator!=(Point a,Point b){return !(a==b);}
using Positions=std::map<std::string,Point>;
inline void need(bool ok,const char *why){if(!ok)throw std::runtime_error(why);}
class Parser {
 const std::string &s;std::size_t at=0;
 static int hex(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
 unsigned code(){unsigned n=0;for(int i=0;i<4;++i){need(at<s.size()&&hex(s[at])>=0,"JSON_ESCAPE");n=(n<<4)|unsigned(hex(s[at++]));}return n;}
 static void utf8(std::string &out,unsigned c){if(c<128)out+=char(c);else if(c<2048){out+=char(0xc0|(c>>6));out+=char(0x80|(c&63));}else if(c<65536){out+=char(0xe0|(c>>12));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}else{out+=char(0xf0|(c>>18));out+=char(0x80|((c>>12)&63));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}}
public:
 // Only a workspace or its verified positions journal opts into the larger budget.
 explicit Parser(const std::string &input,std::size_t maxBytes=MaxBytes):s(input){
  need(maxBytes<=WorkspaceBytes&&s.size()<=maxBytes,"JSON_TOO_LARGE");
 }
 enum class DuplicateFields { Reject, Allow };
 std::size_t offset() const noexcept {return at;}
 void ws(){while(at<s.size()&&(s[at]==' '||s[at]=='\r'||s[at]=='\n'||s[at]=='\t'))++at;}
 bool take(char c){ws();if(at<s.size()&&s[at]==c){++at;return true;}return false;}
 void expect(char c){need(take(c),"JSON_SYNTAX");}
 std::string string(){ws();need(at<s.size()&&s[at++]=='\"',"JSON_STRING");std::string out;
  for(;;){need(at<s.size(),"JSON_STRING");unsigned char c=static_cast<unsigned char>(s[at++]);if(c=='\"')break;need(c>=32,"JSON_CONTROL");
   if(c!='\\'){if(c<128){out+=char(c);continue;}unsigned cp=0;int count=0;unsigned minimum=0;if(c>=0xc2&&c<=0xdf){cp=c&31;count=1;minimum=0x80;}else if(c>=0xe0&&c<=0xef){cp=c&15;count=2;minimum=0x800;}else if(c>=0xf0&&c<=0xf4){cp=c&7;count=3;minimum=0x10000;}else need(false,"JSON_UTF8");for(int n=0;n<count;++n){need(at<s.size(),"JSON_UTF8");unsigned char next=static_cast<unsigned char>(s[at++]);need((next&0xc0)==0x80,"JSON_UTF8");cp=(cp<<6)|(next&63);}need(cp>=minimum&&cp<=0x10ffff&&(cp<0xd800||cp>0xdfff),"JSON_UTF8");utf8(out,cp);continue;}need(at<s.size(),"JSON_ESCAPE");char e=s[at++];
   switch(e){case '\"':case '\\':case '/':out+=e;break;case 'b':out+='\b';break;case 'f':out+='\f';break;case 'n':out+='\n';break;case 'r':out+='\r';break;case 't':out+='\t';break;
    case 'u':{unsigned cp=code();if(cp>=0xd800&&cp<=0xdbff){need(at+1<s.size()&&s[at]=='\\'&&s[at+1]=='u',"JSON_SURROGATE");at+=2;unsigned low=code();need(low>=0xdc00&&low<=0xdfff,"JSON_SURROGATE");cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);}else need(cp<0xdc00||cp>0xdfff,"JSON_SURROGATE");utf8(out,cp);break;}default:need(false,"JSON_ESCAPE");}
  }return out;
 }
 int integer(){ws();bool negative=take('-');need(at<s.size()&&s[at]>='0'&&s[at]<='9',"INTEGER_REQUIRED");
  std::int64_t n=0;const auto start=at;while(at<s.size()&&s[at]>='0'&&s[at]<='9'){n=n*10+(s[at++]-'0');need(n<=CoordinateLimit,"COORDINATE_RANGE");}
  need(at-start==1||s[start]!='0',"JSON_LEADING_ZERO");need(at>=s.size()||(s[at]!='.'&&s[at]!='e'&&s[at]!='E'),"INTEGER_REQUIRED");return negative?-int(n):int(n);
 }
 Positions positions(){Positions out;expect('{');if(take('}'))return out;for(;;){const auto id=string();need(!id.empty()&&id.size()<=MaxIdBytes&&id.find('\0')==std::string::npos,"ID_RANGE");need(id.rfind("file:",0)==0||id.rfind("shell:",0)==0,"ID_FORMAT");expect(':');expect('[');int x=integer();expect(',');int y=integer();expect(']');need(out.emplace(id,Point{x,y}).second,"DUPLICATE_ID");if(take('}'))break;expect(',');}return out;}
 // Duplicate-field policy may be handled per record by callers that only need syntax.
 void skip(unsigned depth=0,DuplicateFields duplicates=DuplicateFields::Reject){need(depth<24,"JSON_DEPTH");ws();need(at<s.size(),"JSON_SYNTAX");
  if(s[at]=='{'){++at;std::set<std::string> keys;if(take('}'))return;for(;;){if(duplicates==DuplicateFields::Reject)need(keys.insert(string()).second,"DUPLICATE_FIELD");else string();expect(':');skip(depth+1,duplicates);if(take('}'))return;expect(',');}}
  if(s[at]=='['){++at;if(take(']'))return;for(;;){skip(depth+1,duplicates);if(take(']'))return;expect(',');}}
  if(s[at]=='\"'){string();return;}
  const auto begin=at;while(at<s.size()&&s[at]!=','&&s[at]!=']'&&s[at]!='}'&&s[at]!=' '&&s[at]!='\r'&&s[at]!='\n'&&s[at]!='\t')++at;need(at>begin,"JSON_VALUE");const auto token=s.substr(begin,at-begin);if(token=="true"||token=="false"||token=="null")return;std::size_t n=0;if(token[n]=='-')++n;need(n<token.size(),"JSON_VALUE");if(token[n]=='0')++n;else{need(token[n]>='1'&&token[n]<='9',"JSON_VALUE");while(n<token.size()&&token[n]>='0'&&token[n]<='9')++n;}if(n<token.size()&&token[n]=='.'){++n;auto start=n;while(n<token.size()&&token[n]>='0'&&token[n]<='9')++n;need(n>start,"JSON_VALUE");}if(n<token.size()&&(token[n]=='e'||token[n]=='E')){++n;if(n<token.size()&&(token[n]=='+'||token[n]=='-'))++n;auto start=n;while(n<token.size()&&token[n]>='0'&&token[n]<='9')++n;need(n>start,"JSON_VALUE");}need(n==token.size(),"JSON_VALUE");
 }
 void validate(){skip();ws();need(at==s.size(),"JSON_TRAILING_DATA");}
 Positions document(bool journal){expect('{');std::set<std::string> keys;Positions out;bool have=false,version=false;
  if(!take('}'))for(;;){auto key=string();need(keys.insert(key).second,"DUPLICATE_FIELD");expect(':');
   if(key==(journal?"positions":"coordinates")){out=positions();have=true;}
   else if(journal&&key=="version"){need(integer()==1,"VERSION");version=true;}
   else{need(!journal,"UNKNOWN_FIELD");skip();}
   if(take('}'))break;expect(',');}
  ws();need(at==s.size()&&have&&(!journal||version),"JSON_SCHEMA");return out;
 }
};
inline Positions parsePlan(const std::string &bytes){return Parser(bytes).document(false);}
inline Positions parseJournal(const std::string &bytes,const Positions &allowed){auto out=Parser(bytes).document(true);for(const auto &p:out)need(allowed.count(p.first)!=0,"UNKNOWN_ID");return out;}
struct Snapshot {Positions positions;std::uint32_t flags=0;int mode=0,iconSize=0;std::string identities;Point gridSpacing{};};
struct Result {bool success=false,rollbackAttempted=false,rollbackComplete=false;std::string error;Snapshot before,actual;};
inline bool stable(const Snapshot &before,const Snapshot &after,const Positions &requested){
 if(before.flags!=after.flags||before.mode!=after.mode||before.iconSize!=after.iconSize||before.identities!=after.identities||before.gridSpacing!=after.gridSpacing||before.positions.size()!=after.positions.size())return false;
 for(const auto &p:before.positions){auto actual=after.positions.find(p.first);if(actual==after.positions.end()||(!requested.count(p.first)&&actual->second!=p.second))return false;}return true;
}
template<class Adapter> bool restore(Adapter &adapter,const Snapshot &before,const Positions &requested,const std::vector<std::string> &attempted,Snapshot &actual){
 bool calls=true;for(auto it=attempted.rbegin();it!=attempted.rend();++it){try{calls=adapter.move(*it,before.positions.at(*it))&&calls;}catch(...){calls=false;}}
 try{actual=adapter.snapshot();return calls&&stable(before,actual,requested)&&actual.positions==before.positions;}catch(...){return false;}
}
template<class Adapter,class Checkpoint> Result apply(Adapter &adapter,const Positions &plan,const Positions &requested,std::uint32_t expectedFlags,Checkpoint checkpoint){
 Result r;std::vector<std::string> attempted;
 try{
  r.before=adapter.snapshot();r.actual=r.before;
  need(r.before.positions==plan,"NATIVE_BASELINE_CHANGED");need(r.before.flags==expectedFlags,"NATIVE_FLAGS_CHANGED");
  for(const auto &p:requested)need(plan.count(p.first)!=0,"UNKNOWN_ID");
  need(requested.empty()||(r.before.flags&1u)==0,"AUTO_ARRANGE_ENABLED");
  if(!requested.empty())checkpoint(r.before,requested);
  for(const auto &p:requested){if(r.before.positions.at(p.first)==p.second)continue;attempted.push_back(p.first);need(adapter.move(p.first,p.second),"NATIVE_MOVE_FAILED");}
  r.actual=adapter.snapshot();need(stable(r.before,r.actual,requested),"UNREQUESTED_OR_VIEW_STATE_CHANGED");
  for(const auto &p:requested){const auto actual=r.actual.positions.at(p.first);const auto grid=r.before.gridSpacing;
   const auto dx=std::int64_t(actual.x)-p.second.x,dy=std::int64_t(actual.y)-p.second.y;
   const auto nearX=dx>=-(std::int64_t(grid.x)/2+1)&&dx<=std::int64_t(grid.x)/2+1;
   const auto nearY=dy>=-(std::int64_t(grid.y)/2+1)&&dy<=std::int64_t(grid.y)/2+1;
   need(actual==p.second||((r.before.flags&4u)!=0&&grid.x>0&&grid.y>0&&nearX&&nearY),"POSITION_READBACK_MISMATCH");
  }
  r.success=true;
 }catch(const std::exception &e){r.error=e.what();}catch(...){r.error="NATIVE_EXCEPTION";}
 if(!r.success&&!attempted.empty()){r.rollbackAttempted=true;r.rollbackComplete=restore(adapter,r.before,requested,attempted,r.actual);}
 return r;
}// Entry point for a UI-visible subset; the transaction still owns a full snapshot.
template<class Adapter,class Checkpoint> Result applySubset(Adapter &adapter,const Positions &plan,const Positions &requested,std::uint32_t expectedFlags,Checkpoint checkpoint){
 Result invalid;
 try{
  invalid.before=adapter.snapshot();invalid.actual=invalid.before;
  for(const auto &p:plan){auto found=invalid.before.positions.find(p.first);need(found!=invalid.before.positions.end(),"PLAN_ID_MISSING");need(found->second==p.second,"PLAN_POSITION_CHANGED");}
  for(const auto &p:requested)need(plan.count(p.first)!=0,"UNKNOWN_ID");
 }catch(const std::exception &e){invalid.error=e.what();return invalid;}catch(...){invalid.error="NATIVE_EXCEPTION";return invalid;}
 return apply(adapter,invalid.before.positions,requested,expectedFlags,checkpoint);
}
}
