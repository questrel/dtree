#pragma once
#include "interval.h"
#include "out.h"
#include "container.h"
#include <algorithm>
#include <cassert>
#include <memory>
#include <optional>
#include <type_traits>
namespace qtl {
//using std::nullptr_t;
#if 1
template <typename T>
static inline std::ostream& operator<<(std::ostream& os, const std::optional<T>& obj){
  using  namespace qtl::literals;
  if( obj ){
    os << "std::optional{"_r <<  *obj << "}"_r;
  }else{
    qtl::ios_base::fmtflags f;
    os >> f;
    os << "std::optional<"_r << qtl::type_name<decltype(*obj)>(f.verbosity) << ">{}"_r;
  }
  return os;
}

template<typename T>
std::ostream &
operator<<(std::ostream &os, const std::vector<T> &obj){
  bool next = false;
  os << "{ ";
  for(auto x : obj){
    if(next){
      os << ", ";
    }
    os << x;
    next = true;
  }
  os << "}";
  return os;
}
template<typename T>
std::ostream &
operator<<(std::ostream &os, const std::set<T> &obj){
  bool next = false;
  os << "{";
  if( obj.size()>1 ){ os << "\n"; }
  //  auto qs = qtl::ostringstream();
  for(auto x : obj){
    if(next){
      os << ", ";
    }
    os << x;
    next = true;
  }
  //  auto rs=qtl::rstr(qs.str());
  //  if( qs.str().size()>20 ){ os << "\n"_r; }
  //os<<rs;
  os << "}\n";
  return os;
}
template<typename T>
#define BASE_T std::vector<T>
class sample /*: public BASE_T*/ {
  // C++17: Changed from vector inheritance to composition
  BASE_T base_vec_;
  using base_t=BASE_T;
#undef BASE_T
  int n=0;
  int lg=0; // log2(count)
  int nl=1;
public:
  int count=0;

  sample() = default;
  sample(const sample&) = default;

  // Vector compatibility methods
  auto begin() const { return base_vec_.begin(); }
  auto end() const { return base_vec_.end(); }
  auto size() const { return base_vec_.size(); }
  auto empty() const { return base_vec_.empty(); }

  void push_back( const T& v){
    if( ++count >= n ){ // ∫ lg(x)/x dx ∝ lg^2(x)
      base_vec_.push_back(v); // v.size() = O(lg^2(count))
      if( lg ){ n += count/lg; }
    }
    if( count > nl ){
      ++lg;
      nl |= count;
    }
  }
  void clear(){
    base_vec_.clear();
    count=0;
    n=0;
    lg=0;
    nl=1;
  }
  inline auto& write(std::ostream &os=std::cout)const{
    os << "{";
    os << " count="<< count;
    os << " size()="<< base_vec_.size();
    os << " base_vec_="<< base_vec_;
    os << "}";
    return os;
  }
  friend std::ostream& operator<<(std::ostream &os, const sample &o ){
    return o.write(os);
  }
}; // end class sample

template<typename T>
std::ostream &
operator<<(std::ostream &os, const std::shared_ptr<T> &obj){
  os << "{ ";
  os << "use_count()=" << obj.use_count() << ", ";
  os << "get()=" << obj.get() ;
  if( obj.get() ){
     os << "=" << *obj.get();
  }
  os << " }";
  return os;
}
template<typename T>
std::ostream &
operator<<(std::ostream &os, const std::weak_ptr<T> &obj){
  os << "{ ";
  os << "use_count()=" << obj.use_count() << ", ";
  if( !obj.expired() ){ os << "lock()=" << obj.lock() << " "; }
  os << "}";
  return os;
}
#endif

#if 0
/*
    class lattice:public map<path,shared_ptr<vertex>{};

    class splits{ qtl::interval bounds;  vector< boundary_t>& div; }
    class splits::itetator{
     splits* base;
     bool first;
     std::set<boundary_t>::const_iterator it;
   }
   class facets:public shared_ptr<vector<splits>{}
   class facets::iterator public tuple<int /*d()*/,splits::iterator /*it()*/>{}
   class vertex:public variant< vector<row>>, vector<splits> >{};

   class path:public std::vector<interval>{}

    class kv:public std::pair<path /*path()*/ ,std::shared_ptr<vertex> /*vertex()*/{  }

 class lattice::pve:public tuple< path, shared_ptr<vertex>, requirements > {
  class lattice::pve::iterator{
    {
    pve* r();
#  if 0
    {
    facets f();
    facets::iterator it();
    }
#  else
    range<facets>
#  endif
      }
    kleen e;
  };

  class lattice::itertator{
    stack;
    range<rows>;
    sample<row>pass;
    sample<row>fail;
   ];
 }
   */
#endif
template<class R, class I = typename std::remove_const_t<typename std::remove_pointer_t<std::remove_reference_t<R>>::iterator>>
#define BASE_T std::pair<R *, I>
class range : public BASE_T {
public:
  using base_t = BASE_T;
#undef BASE_T
  using base_t::base_t;
  auto it() const {
    return std::get<1>(*this);
  }
  auto &it(){
    return std::get<1>(*this);
  }
  auto r() const {
    return std::get<0>(*this);
  }
  auto &r(){
    return std::get<0>(*this);
  }
static inline /*const*/ R empty_v={};
range(){}
  range(R *o, const I &i)
    : base_t(o, i){
    assert(o);
  }
  //   range(const R&o):base_t(o,static_cast<I>(const_cast<R>(o)->begin())){}

 range(R *o):base_t(o, o->begin()){}
  auto operator*(){
    return *it();
  }
 range(nullptr_t n):range(&empty_v){}
  auto operator++(){
    return ++it();
  }
  bool operator!=(const I &t)const{
    return it() != t;
  }
  template<typename T>
  bool operator==(T t)const{
    return !(*this != t);
  }
  bool operator!=(std::nullptr_t n) const {
    return it() != end();
  }
  bool operator==(std::nullptr_t n) const {
    return !(it() != end());
  }
  auto begin() const {
    return r()->begin();
  }
  auto end() const {
    return r()->end();
  }
 inline auto& write(std::ostream &os=std::cout)const{
   os << "{" << r() << "," ;
   if( !r() || it()==end() ){ os << "end()"; }else{ os << *it(); }
   os << "}";
   return os;
 }
  auto operator=(std::nullptr_t n){
    r()=const_cast<R*>(&empty_v);
    it()=r()->end();
  }
#if 1
friend std::ostream& operator<<(std::ostream &os, const range<R> &o){
      o.write(os);
      return os;
}
#endif
}; // end template class range

#define BASE_T std::vector<lex::scalar>
 class row : public BASE_T {
  using base_t = BASE_T;
#undef BASE_T
  template<typename S>
    static inline std::vector<lex::scalar> ss(const std::vector<S> &v){
    std::vector<lex::scalar> s;
    s.reserve(v.size());
    for( auto x:v ){
      s.push_back(x);
    }
    return s;
  }

public:
  using base_t::base_t;
  row(const std::vector<lex::scalar> &v) : base_t(v){}

  template<typename S=lex::string>
    row(const std::vector<S> &v): base_t(ss(v)){}

  bool operator<(const row &r) const {
    return std::lexicographical_compare(begin(), end(), r.begin(), r.end(),
      [](const lex::scalar &a, const lex::scalar &b){ return a < b; });
  }
  bool operator==(const row &r) const {
    if (size() != r.size()) return false;
    for (size_t i = 0; i < size(); ++i)
      if (!((*this)[i] == r[i])) return false;
    return true;
  }
  auto operator+(const row &r) const {
    auto ret = *this;
    for(auto x : r){
      ret.push_back(x);
    }
    return ret;
  }
  using lex_t=lex::vector<lex::scalar>;
  operator lex_t(){
    lex_t ret;
    ret = *this;
    return ret;
  }
  operator lex::string(){
    lex::string ret;
    ret=(lex_t)*this;
    return ret;
  }

}; // end class row

#define BASE_T std::vector<row>
class rows : public BASE_T {
  using base_t = BASE_T;
#undef BASE_T
public:
  using base_t::base_t;
#if 0
#  define BASE_T std::tuple<rows *, std::vector<roe>::iterator>
       class iterator:public BASE_T{
         using base_t=BASE_T;
#  undef BASE_T
         public:
         using  base_t::base_t;
	 auto it(){ return std::get<1>(*this); }
	 auto r(){ return std::get<0>(*this); }
	 auto operator*(){ return *it(); }
       }; // end class rows::iterator
#endif
  using lex_t=lex::vector<row::lex_t>;
  operator lex_t(){
    lex_t ret;
    ret=*this;
    return ret;
  }
  operator lex::string(){
    lex::string ret;
    ret=(lex_t)*this;
    return ret;
  }
}; // end class rows
} // end namespace qtl
