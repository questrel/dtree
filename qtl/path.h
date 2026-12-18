#pragma once
#include <cstring>
#include "interval.h"
#include "out.h"
#include "tree.h"
#include "row.h"
namespace qtl {

class segment {
public:
  int      d;
  qtl::interval interval;
  segment(int d, const qtl::interval &i)
    : d(d)
    , interval(i){}
  std::ostream &write(std::ostream &os = std::cerr) const {
    //	 os << NAMED_MEMBERS( this, d, interval );
    os << "{ d=" << d << ", interval=" << interval << "}";
    return os;
  }
#if 1
  friend std::ostream &operator<<(std::ostream &os, const segment &o){
    o.write(os);
    return os;
  }
#endif
}; // end class segment

#define BASE_T std::vector<interval>
class path : public BASE_T {
  using base_t = BASE_T;
#undef BASE_T
public:
  using base_t::base_t;
  class requirements;
  //       operator base_t(){ return *(base_t*)this; }
  base_t base_v(){
    return *(base_t *)this;
  }
  template<class L>
  path(const std::vector<L> &v){
    for(auto x : v){
    base_t:
      push_back(x);
    }
  }
  base_t base_v() const {
    return *(base_t *)this;
  }
  path operator+=(const segment &s){
    while(size() <= s.d){
      push_back({});
    }
    (*this)[s.d] = (*this)[s.d] && s.interval;
    return *this;
  }
  path operator+(const segment &s) const {
    path ret = *this;
    return ret += s;
  }
  path trim(){
    while( size() && !back().is_point() ){ pop_back(); }
    return *this;
  }
#define BASE_T intvec<lex::scalar>
  class pathspec:public BASE_T{
    using base_t=BASE_T;
    #undef BASE_T
  public:
    using base_t::base_t;
    //    pathspec(const path&p):base_t(p.base_v()){}
    //      operator base_t(){ return *(base_t*)this; }
    kleen satisfies(const requirements &r) const ;
    kleen satisfies(const std::vector<lex::scalar> &p) const {
    auto i   = (*this).begin();
    auto r   = (p).begin();
    auto ret = kleen::T;
    while(i != (*this).end() && r != p.end()){
      ret = ret & ((*i) == *r);
      if(ret == kleen::F){
        break;
      }
      ++i;
      ++r;
    }
    return ret;
  }
    kleen satisfies(const optexpr<interval,intvec<lex::scalar>> &e) const {
      return e.admits(*this);
    }
  }; // end class pathspec
  using expr=optree<interval,intvec<lex::scalar>>;
  using optexpr=optexpr<interval,intvec<lex::scalar>>;

 pathspec operator,(const std::vector<lex::scalar> &v)const{
    return pathspec(*this,v);
  }
  path operator+(const std::vector<lex::scalar> &v){
    NOTRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << v << ")" << '\n'; )
    NOTRACE( this->write(std::cerr); std::cerr << '\n'; )
    path ret = *this;
    ret.reserve(ret.size()+v.size());
    auto j   = v.begin();
    for(auto &i : ret){
      if(!i.is_point()){
	  if( j==v.end() ){
          return ret.trim();
	  }
        i = *j;
	  ++j;
      }
    }
    while(j != v.end()){
      ret.push_back(*j);
      ++j;
    }
    NOTRACE( std::cerr << ret << ".trim()\n"; )
    return ret.trim();
  }
#if 1
  //  namespace qtl{//
  template<class T,
           typename = std::enable_if_t<!std::is_same_v<char, T> && !std::is_convertible_v<T, std::string> && !std::is_pointer_v<T>> // ok
           ,
           typename = typename T::iterator
#  if 0
  ,class O, typename=std::enable_if_t<std::is_base_of_v<std::ostream,O>|std::is_same_v<O&,std::ostream&>>
>
  std::ostream& operator<<(O& os, const T& obj)
#  else
           >
  friend std::ostream &operator<<(std::ostream &os, const T &obj)
#  endif
           {
   NOTRACE(std::cerr << __PRETTY_FUNCTION__ << has_mapped_type<T>::value << '\n'; )
   NOTRACE(std::cerr << __PRETTY_FUNCTION__ << is_mappish<T>{} << '\n'; )
    qtl::ios_base::fmtflags f;
    using namespace qtl::literals;
    os >> f;
    os << qtl::type_name<decltype(obj)>(f.verbosity);
    os << "{"_r;
    auto qs = qtl::ostringstream();
    //  ./qtl/store.h:255:5: error: invalid operands to binary expression ('qtl::ostringstream' and 'qtl::ios_base::fmtflags')
    //  qs<<f;

    //  auto sep=f.fs;
   if(f.verbosity >= qtl::ios_base::fmtflags::id){
      //    ./qtl/store.h:258:10: error: invalid operands to binary expression ('qtl::ostringstream' and 'qtl::setverbose')
      //      qs << qtl::setverbose(qtl::ios_base::fmtflags::generic);
    }
   if constexpr( /*has_mapped_type<T>::value*/ is_mappish<T>{} ){
      qs << f.rs;
      qtl::rstr<std::string> indent = std::string((f.indent + 1) * 2, ' ');
      for(auto [k, v] : obj){
        if constexpr(std::is_pointer_v<decltype(v/*.get()*/ )>){
          qs << indent << "{"_r << k << ", /*"_r << v << "*/"_r;
	    auto qss = qtl::ostringstream();
	    qss<<f.rs;
          if(v){
	      qss << *v;
	      //  qs << *v;
          }
  	    auto rss=qtl::rstr(qss.str());
  	    if( qss.str().size()>10 ){ qs << "\n"_r; }
  	    qs<<rss;
          qs << "},"_r << f.rs;
        } else {
          qs << indent << "{"_r << k << "/*:*/, "_r << v << "},\n"_r << f.rs;
        }
      }
    }else{
      //      sep=f.fs;
      bool next = false;
      for(auto i : obj){
        if(next){
          qs << f.fs;
        }
        NOTRACE( std::cerr << has_mapped_type<T>::value  << '\n'; );
        NOTRACE( std::cerr <<  qtl::type_name<T>() << '\n'; );
        NOTRACE( std::cerr <<  qtl::type_name<typename T::mapped_type>() << '\n'; );
	            qs << i;
	  //          i.write(qs);
        next = true;
      }
    }
    os << qtl::rstr(qs.str());
    os << "}"_r;
    //  os << f;
    return os;
  }
//}; // end namespace qtl
#endif
#if 0
  bool operator<(const path &p) const { // lexicographical compare for map<>
   /**/NOTRACE(
        //  /* operator<<( (std::cerr << __PRETTY_FUNCTION__ << "(" ), (base_t)*this ) << ", " << (base_t)p << ")\n"; */
        std::cerr << __PRETTY_FUNCTION__ << "(" << *(base_t *)this << ", " << *(base_t *)&p << ")\n";)
    lex::string s0 = *this;
    lex::string s1 = p;
   /**/NOTRACE(std::cerr << s0 << '<' << s1 << '=' << (s0 < s1) << '\n';)
    return s0 < s1;
  }
#else
  // Compares the encodings byte by byte without building them. The encoding of a path is
  // the concatenation, over its intervals and each interval's two boundaries, of the
  // boundary value's bytes followed by eof(ma()) (see path::operator lex::string,
  // basic_interval::operator lex::string and basic_boundary::operator lex::string), and
  // lex::string's < is a plain byte compare of those concatenations.
  // check_compare: 0 = streaming compare, 1 = also build the strings and abort on any difference.
  static inline int check_compare=0;
  static inline unsigned long long compare_checked=0;
  class byte_cursor{
    const path &p;
    size_t iv=0;   // interval index
    int bd=0;      // boundary 0 or 1
    int part=0;    // 0 = value bytes, 1 = eof bytes
    std::string eofb;
  public:
    explicit byte_cursor(const path &p):p(p){}
    // next nonempty piece, or an empty view at the end
    std::string_view next(){
      while(iv<p.size()){
        const auto &b=p[iv][bd];
        std::string_view r;
        if(part==0){
          const lex::string &t=b.value()._this; // what basic_boundary::operator lex::string appends
          r = t._opt ? std::string_view(*t._opt) : t._this;
          part=1;
        }else{
          eofb=(std::string)lex::eof((int)b.ma());
          r=eofb;
          part=0;
          if(++bd==2){ bd=0; ++iv; }
        }
        if(!r.empty()){ return r; }
      }
      return {};
    }
  };
  static bool streaming_less(const path &lhs, const path &rhs){
    byte_cursor a(lhs), b(rhs);
    std::string_view x=a.next(), y=b.next();
    for(;;){
      if(x.empty()){ return !y.empty(); }
      if(y.empty()){ return false; }
      size_t n=std::min(x.size(),y.size());
      int c=std::memcmp(x.data(),y.data(),n);
      if(c){ return c<0; }
      x.remove_prefix(n);
      y.remove_prefix(n);
      if(x.empty()){ x=a.next(); }
      if(y.empty()){ y=b.next(); }
    }
  }
  class lexicographical_less{
  public:
    /*constexpr*/ bool operator()(const path &lhs, const path &rhs) const
  {
    bool r=streaming_less(lhs,rhs);
    if(check_compare){
      lex::string s0 = lhs;
      lex::string s1 = rhs;
      ++compare_checked;
      if(r != (s0 < s1)){
        std::cerr << "path compare mismatch: " << lhs << " vs " << rhs << '\n';
        std::abort();
      }
    }
    return r;
  }
  }; // end class path::lexicographical_less
#endif



  kleen satisfies(const std::vector<lex::scalar> &p) const {
    NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << p << ')' << '\n';)
    auto i   = (*this).begin();
    auto r   = (p).begin();
    auto ret = kleen::T;
    while(i != (*this).end() && r != p.end()){
	NOTRACE( std::cerr << "ret = " << ret << " & (" << *i << " == " << *r << ");\n"; )
      ret = ret & (*i == *r);
      if( ret == kleen::F){
        break;
      }
      ++i;
      ++r;
    }
    return ret;
  }
  kleen satisfies(const optexpr &e) const {
    return e.admits(*this);
  }
#define BASE_T std::tuple<row , optexpr>
  class requirements : public BASE_T {
    using base_t = BASE_T;
#undef BASE_T
    using base_t::base_t;
    using this_t = requirements;

  public:
    auto prefix() const {
      return std::get<0>(*this);
    }
    auto &prefix(){
      return std::get<0>(*this);
    }
    auto expr() const {
      return std::get<1>(*this);
    }
    auto &expr(){
      return std::get<1>(*this);
    }
    requirements(){}
  requirements(const std::vector<lex::scalar> &p, const optexpr &e = {})
      : base_t(p, e){}
    static inline std::ostream &write(std::ostream &os, const requirements &r){
      os << '[' << r.prefix() << ']';
      if(r.expr()){
        os << '[' << (*r.expr()).stringify() << ']';
      }
      return os;
    }
template<typename R>
    bool admits(const R &p)const{
	NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
  	NOTRACE( std::cerr << *this << ": " << p  << '\n'; )
	NOTRACE( std::cerr << "prefix()= " << prefix()  << '\n'; )

	// local copy of prefix() required: prefix() returns a temporary, so taking
	// .begin() on it directly gives a dangling iterator.
	// (fuzz crash: id:000001,sig:11,src:000069,op:flip8,pos:965 — heap-use-after-free)
	auto pref=prefix();
      auto i   = pref.begin();
	if( !prefix().empty() ){ NOTRACE( std::cerr << "*prefix().begin()=" << *(prefix().begin()) << '\n'; ) }
	if( !pref.empty() ){ NOTRACE( std::cerr << "*pref.begin()=" << *i << '\n'; ) }
	if( (p).size() < pref.size() ){ return false; } // shorter than the prefix
      auto r   = (p).begin();
      if( !(p).empty() ){ NOTRACE( std::cerr << "*row.begin()=" << *r << '\n'; ) }
      while( i != pref.end()
         && r != p.end()
      ){
	  NOTRACE( std::cerr << *i << "?=" << *r << '\n'; )
        if( *i != *r ){ return false; }
        ++i;
        ++r;
      }
	if( expr().has_value() && expr().value().cachevalue.has_value() ){
	  NOTRACE( std::cerr <<  expr().value() << '\n'; );
      }
	NOTRACE(
	      auto t= expr().admits(path(p)) ;
	      std::cerr << "expr().admits(path(p))=" << t <<"; !=F,=T"<< (t!=kleen::F) <<","<<  (t==kleen::T) << "\n";
       );
      return expr().admits(path(p))==kleen::T;
    }
  }; // end class requirements

  friend std::ostream &operator<<(std::ostream &os, const requirements &o){
    o.write(os, o);
    return os;
  }
  kleen satisfies(const requirements &r) const {
   /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << r << ')' << '\n';)
	NOTRACE( std::cerr << *this << '\n';)
	auto ret = satisfies(r.prefix());
    if(ret == kleen::F){
      return ret;
    }
    NOTRACE(std::cerr << "=" << ret << "&&" << satisfies(r.expr()) << '\n';)
	return ret & satisfies(r.expr());
  }
  operator lex::string() const {
    lex::string ret;
    for(auto x : *this){
      lex::string xs = x;
      NOTRACE(std::cerr << "+=" << x << "(" << xs << ")";);
      ret += xs;
      NOTRACE(std::cerr << ret.size() << '\n';);
    }
    return ret;
  }
  using lex_t=lex::vector<interval::lex_t>;
  operator lex_t(){
    NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
    lex_t ret;
    for( auto x:*this ){
      NOTRACE(std::cerr << x << '\n';)
	ret.push_back(x);
    }
    NOTRACE(std::cerr << "=" << ret << '\n';)
    return ret;
  }
  // function 'write' with deduced return type cannot be used before it is defined
  inline /*auto*/ /**/std::ostream/**/ & write(std::ostream &os=std::cout)const{
    os << (base_t)*this << '\n';
      return os;
  }
  // function 'operator<<' with deduced return type cannot be used before it is defined
  friend /*auto*/ /**/std::ostream/**/& operator<<(std::ostream &os, const path &o){
    o.write(os);
    return os;
  }

  path(const lex_t &l){
     NOTRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << l << ")" << "\n"; )
     for( auto x:l ){
       NOTRACE(std::cerr << "x:" << x << "\n"; )
	   interval i=x;
	   NOTRACE(std::cerr << "i:" << i << "\n"; )
	   base_t::push_back(i);
     }
    NOTRACE(std::cerr << "*this:" << *this << "\n"; )
  }
}; // end class path

// Out-of-class definition deferred past requirements definition.
inline kleen path::pathspec::satisfies(const path::requirements &r) const {
  /*NO*/TRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << r << ')' << '\n';)
	NOTRACE( std::cerr << *this << '\n';)
	auto ret = satisfies(r.prefix());
  if(ret == kleen::F){
    return ret;
  }
  NOTRACE(std::cerr << "=" << ret << "&&" << satisfies(r.expr()) << '\n';)
	return ret & satisfies(r.expr());
}

inline row operator+(const row &v, const path &p){
#ifndef NOELIDECOLUMN
  row ret;
  ret.reserve(std::max(p.size(), v.size()));
  auto j = v.begin();
  for(auto i : p){
    if(i.is_point()){
      ret.push_back(i.l().value().raw());
    } else if(j != v.end()){
      ret.push_back(*(j++));
    } else {
      ret.push_back(nullptr);
    }
  }
  for(; j != v.end(); ++j){
    ret.push_back(*j);
  }
  return ret;
#else
  return v;
#endif
}

inline row operator%(const row &v, const path &p){
#ifndef NOELIDECOLUMN
  row ret;
  auto j = v.begin();
  for(auto i : p){
    if( j==v.end() ){
      return ret;
    }
    if(!i.is_point()){
      ret.push_back(*j);
    }
    ++j;
  }
  while(j != v.end()){
    ret.push_back(*j);
    ++j;
  }
  return ret;
#else
  return v;
#endif
}

inline int operator+(int i, const path &p){
#ifndef NOELIDECOLUMN
  for(auto x = p.begin(); x != p.end(); ++x){
    if( !x->is_point() && i-- == 0){
      return std::distance(p.begin(), x);
    }
  }
  return p.size() + i;
#else
  return i;
#endif
}

inline int operator%(int i, const path &p){
#ifndef NOELIDECOLUMN
  int ret = i;
#if __linux__ || __clang_major__ < 7
  #else
  std::
  #endif
  for_each_n(p.begin(), std::min(i + 1,(int)p.size()), [&ret](auto &x){ if( x.is_point() ){ --ret; } });
  return ret;
#else
  return i;
#endif
}

} // end namespace qtl
