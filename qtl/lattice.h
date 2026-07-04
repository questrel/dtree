#pragma once
#include "interval.h"
#include "out.h"
#include "row.h"
#include "path.h"
namespace qtl {

using boundary_t = interval::b_t;

#define BASE_T std::set<boundary_t>
class parts : public BASE_T {
  using base_t = BASE_T;
#undef BASE_T
public:
  using base_t::base_t;
  using lex_t = lex::set<boundary_t::lex_t>;
  operator lex_t(){
    lex_t ret;
    ret = *this;
    return ret;
  }
  parts(const base_t &b) : base_t(b){}
  operator lex::string(){
    lex::string ret;
    ret = (lex_t)*this;
    return ret;
  }
}; // end class parts

#define BASE_T std::tuple<interval, /*parts*/ std::set<boundary_t>>
class splits : public BASE_T {
  using base_t = BASE_T;
#undef BASE_T
public:
  using base_t::base_t;

  //      qtl::interval bounds;
  auto bounds() const {
    return std::get<0>(*(base_t *)this);
  }
  auto &bounds(){
    return std::get<0>(*(base_t *)this);
  }
  auto &div() const {
   /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
   /**/NOTRACE(std::cerr << "this=" << this << '\n';)
    return std::get<1>(*(base_t *)this);
  }
  auto empty() const {
    return div().empty();
  }
  splits(const interval &b, const std::set<boundary_t> &d)
    : base_t(b, d){
   /**/TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
	/**/TRACE(std::cerr << b << ", " << d << '\n';)
  }

  class iterator : public std::set<boundary_t>::const_iterator {
    using base_v = std::set<boundary_t>;
    using base_t = base_v::const_iterator;
  public:
    bool first;
    boundary_t l()const{
      return first ? base->bounds().l() : *(*(base_t *)this);
    }
    boundary_t r(const base_t &i)const{
      return i == base->div().end() ? base->bounds().u() : *i;
    }
    boundary_t u()const{
      return r(std::next(*(base_t *)this, (first ? 0 : 1)));
    }

    public:
    const splits *base;
    interval operator*(){
      return { l(), u() };
    }
    iterator operator++(){
      NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
      NOTRACE(std::cerr << *this << '\n';)
      if(first){
        first = false;
      } else {
        base_t::operator++();
      }
      NOTRACE(std::cerr << __FUNCTION__ << '=' << *this << '\n';)
      return *this;
    }
    bool operator!=(const iterator &e)const{
      return first != e.first || *(base_t *)this != (base_t)e;
    }
    bool operator!=(nullptr_t n)const{
      return first != false || *(base_t *)this != base->div().end();
    }
    iterator(){
     NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
    }
    iterator(const splits *b, base_t i, bool f = true)
      : base(b)
      , base_t(i)
      , first(f){
     TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
     TRACE(std::cerr << "this=" << this << '\n';)
     TRACE(std::cerr << "b=" << b << '\n';)
    }
    auto operator=(nullptr_t n){
      first=false;
      *(base_t *)this=base->div().end();
      return *this;
    }
    inline auto& write(std::ostream &os=std::cout)const{
      os << "{" << first << ":*" << base << ":" << *base;
      if( *(base_t*)this != base->div().end() ){
        os << ":" << l() << "," << u();
      }else{
        os << "end()";
      }
      os << "}";
      return os;
    }

  }; // end class splits::iterator;
  using lex_t=parts::lex_t;
  splits( const lex_t &l ){
     TRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << l << ")" << '\n'; )
       if( l._this.data()[0]=='f' ){
         auto debughook=1;
       }
     auto ls=static_cast<lex::set<boundary_t/*,1*/>>(l);
     NOTRACE( std::cerr << qtl::type_name<decltype(ls)>() << ls << '\n'; )
     NOTRACE( std::cerr << "static_cast<lex::set<boundary_t>>(l)" << static_cast<std::set<boundary_t>>(ls) << '\n'; )
       parts p = static_cast<std::set<boundary_t>>(ls);
     NOTRACE( std::cerr << "(parts)" << p << '\n'; )
       *this={(interval){},p};
     NOTRACE( std::cerr << __FUNCTION__ << "=" << *this  << '\n'; )
  }
  operator lex_t(){
    lex_t ret = div();
    return ret;
  }
#if 1
  friend std::ostream& operator<<(std::ostream &os, const iterator &o){
    o.write(os);
    return os;
  }
#endif
  iterator begin() const {
   /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
   /**/NOTRACE(std::cerr << "this=" << this << '\n';)
    return iterator(this, div().begin());
  }
  iterator end() const {
    return iterator(this, div().end(), false);
  }
  static inline std::ostream &write(std::ostream &os, const splits &t, int indent = 0){
    os << "{bounds" << t.bounds() << ", ";
    os << "div=" << t.div() << "}";
    return os;
  }
  friend std::ostream& operator<<(std::ostream&, const splits&);

}; // end class splits

inline std::ostream &operator<<(std::ostream &os, const splits &o){
  o.write(os, o);
  return os;
}

// Phase2 C2b.2b: was a hardcoded `return 0;` stub. That was harmless while
// no split ever committed (F10d/C1 finding: split(ki,i,b)'s commit call was
// disabled since 30911f3), and happens to still work for single-column
// stores (column 0 is the only populated dimension), but breaks as soon as a
// split lands on any column other than 0: an interior vertex's divs() vector
// is sized `i+1` with only index `i` populated (store.h split(ki,i,b) and
// split_leaf both do this -- see store.h ~1459-1460, ~1548-1549), so
// divs()[0] for i>0 is a default-constructed (empty) `splits`, and
// iterating an empty `splits` is itself broken (splits::iterator's
// operator!= compares `first` flags first, so begin()!=end() even when the
// underlying std::set is empty -- see splits::begin()/end() above -- yielding
// a bogus interval and eventually incrementing a std::set end() iterator).
// Fixed to pick the first actually-populated dimension; with the current
// (single-boundary-per-split) construction there is always at most one.
inline int choose(const std::vector<splits> &s){
  for(std::size_t i=0;i<s.size();++i){
    if( !s[i].empty() ){ return (int)i; }
  }
  return 0;
}

// ^= (consensus): keep l if l and r agree exactly; clear l to empty if they differ.
inline splits& operator^=(splits &l, const splits &r){
  if( l.bounds().l()!=r.bounds().l() || l.bounds().u()!= r.bounds().u() ){ NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << l << " != " << r << ")\n"; ) return l=splits(); }
  if( l.div() != r.div() ){ return l=splits(); }
  return l;
}

inline std::optional<splits>& operator^=(std::optional<splits>&l, const splits &r){
  if( !l ){
    l = r;
  }else{
    *l ^= r;
  }
  return l;
}

inline std::vector<splits>& operator^=(std::vector<splits> &l,const std::vector<splits> &r){
  if( r.size()<l.size() ){ l.resize(r.size()); }
  for( int i=0;i<(int)l.size();i++ ){
    l[i]^=r[i];
  }
  return l;
}

inline std::optional<std::vector<splits>>& operator^=(std::optional<std::vector<splits>> &l,const std::vector<splits> &r){
  NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << l << " ^= " << r << ")\n"; )
  if( l ){
    *l ^= r;
    NOTRACE( std::cerr << __FUNCTION__ << "=" << *l << "\n"; )
  }else{
    l = r;
  }
  return l;
}

#define BASE_T std::vector<splits>*
class facets /*: public BASE_T*/ {
  using base_t = BASE_T;
#undef BASE_T
  base_t base_;

public:
    //    using base_t::base_t;

  auto base()const{
    return base_;
  }
  facets(){}
  facets(/*const*/ std::vector<splits> *s)
    : base_(s){
   /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
   /**/NOTRACE(std::cerr << "this=" << this << '\n';)
   /**/NOTRACE(std::cerr << "s=" << s << " base()=" << base() << '\n';)
  }

#define BASE_T std::tuple<int, splits::iterator>
  class iterator : public BASE_T {
    using base_t = BASE_T;
#undef BASE_T
  public:
    using base_t::base_t;
    iterator(){
     /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
    }
    auto& d(){
      return std::get<0>(*(base_t *)this);
    }
    auto d() const {
      return std::get<0>(*(base_t *)this);
    }
    auto& it(){
      return std::get<1>(*(base_t *)this);
    }
    auto it() const {
      return std::get<1>(*(base_t *)this);
    }
    auto operator!=(const iterator &i) const {
      return d() != i.d() || it() != i.it();
    }
    template<typename T>
    auto operator!=(T t) const {
      return it() != t;
    }
    template<typename T>
    auto operator==(T t) const {
      return !(*this != t);
    }
    segment operator*() const {
      return { d(), *it() };
    }
    auto operator++(){
   /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
      return ++it();
      NOTRACE(std::cerr << __FUNCTION__ << '=' << *this << '\n';)
    }
    iterator &operator=(const iterator &other) = default;
    iterator(const iterator &)                 = default;
    auto operator=(nullptr_t n){
      it()=nullptr;
      return *this;
    }
    inline auto& write(std::ostream &os=std::cout)const{
      os << "{ d()="<< d() << "," << "it()=" << it() << "}" << '\n';
      return os;
    }
  }; // end class facets::iterator
  friend std::ostream& operator<<(std::ostream &os, const iterator &o){
    o.write(os);
    return os;
  }
  iterator begin() const {
   /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
   /**/NOTRACE(std::cerr << "this=" << (void *)this << '\n';)
   /**/NOTRACE(std::cerr <<  "*this=" << *this << '\n';)
    /**/NOTRACE(std::cerr <<  "this->base()=" << this->base() << '\n';)
    /**/NOTRACE(std::cerr <<  "*this->base()=" << *this->base() << '\n';)
    int d = 0;
    for(auto x : *this->base() ){
      if(!x.empty()){
        break;
      }
      ++d;
    }
   /**/NOTRACE(std::cerr << "d=" << d << '\n';)
   /**/NOTRACE(std::cerr << "&(**(base_t*)this)[d]=" << &(*this->base())[d] << '\n';)
   /**/NOTRACE(std::cerr << "(**(base_t*)this)[d]=" << (*this->base())[d] << '\n';)
   /**/NOTRACE(std::cerr << iterator(d, (*this->base())[d].begin()) << '\n';)
    return iterator(d, (*this->base())[d].begin());
  }
  auto end() const {
    return nullptr;
  }
  inline auto& write(std::ostream &os=std::cout)const{
    os << base_;
    return os;
  }
}; // end class facets

inline std::ostream &operator<<(std::ostream &os, const facets &o){
  o.write(os);
  return os;
}

#define BASE_T std::variant<rows, std::vector<splits>>
class vertex : public BASE_T {
  using base_t = BASE_T;
#undef BASE_T
public:
  using base_t::base_t;
  auto log() const {
    return std::get<0>(*(base_t *)this);
  }
  auto &log(){
    return std::get<0>(*(base_t *)this);
  }
  auto divs() const {
    return std::get<1>(*(base_t *)this);
  }
  auto &divs(){
    return std::get<1>(*(base_t *)this);
  }
  operator auto(){
    std::tuple<std::vector<splits>,rows> ret;
    if( index()==0 ){
      ret={{},log()};
    }else{
      ret={divs(),{}};
    }
    return ret;
  }
  using lex_t=lex::tuple<lex::vector<splits::lex_t>,rows::lex_t>;
  vertex(const lex_t &l){
          NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << l << ")" << '\n'; )
          std::tuple<lex::vector<splits::lex_t>,rows::lex_t>st=l;
          auto [lv,lr]=st;
          NOTRACE( std::cerr << "{lv,lr}:" << lv << "," << lr << "}" << '\n'; )
          std::vector<splits::lex_t> v = lv;
          if( v.size()==0  ){
            decltype(lr)::std_t ls = lr;
            rows r;
            for( auto x:ls ){
               NOTRACE( std::cerr << '(' << qtl::type_name<decltype(x)>() << ')' << x << '\n'; )
               NOTRACE( std::cerr << qtl::type_name<decltype(r[0])>() << '\n'; )
               NOTRACE( std::cerr << qtl::type_name<decltype(r)::value_type>() << '\n'; )
               NOTRACE( std::cerr << qtl::type_name<decltype(x)::std_t>() << '\n'; )
               decltype(x)::std_t sx=x;
               NOTRACE( std::cerr << '(' << qtl::type_name<decltype(sx)>() << ')' << x << '\n'; )
               r.push_back(sx);
            }
            NOTRACE( std::cerr << "r:" << r << '\n'; )
            *this=r;
            NOTRACE( std::cerr << "log():" << log() << '\n'; )
          }else{
            NOTRACE(std::cerr << "v:" << v << '\n';  )
            std::vector<splits> ss;
            for( auto x:v ){
              splits s=x;
              NOTRACE(std::cerr << s << "=" << x << '\n';  )
              ss.push_back( s);
            }
            NOTRACE(std::cerr << "ss:" << ss << '\n';  )
            NOTRACE( std::cerr << this->index() << '\n'; )
            *this=ss;
            NOTRACE( std::cerr << this->index() << '\n'; )
          }
          NOTRACE(std::cerr << __FUNCTION__ << '=' << *this << '\n'; )
  }
  operator lex_t(){
    NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
    std::vector<splits::lex_t> sl;
    NOTRACE( std::cerr << (*this).index() << '\n'; )
    NOTRACE( std::cerr << *this << '\n'; )
    if( (*this).index()==1 ){
      for( auto x:divs() ){
        splits::lex_t l=x;
        NOTRACE( std::cerr << l << "=" << x << "\n"; )
        sl.push_back(l);
      }
    }
    rows::lex_t r;
    if( (*this).index()==0 ){
      r=log();
      NOTRACE( std::cerr << r << "=" << log() << "\n"; )
    };
    return {sl,r};
  }
  operator lex::string(){
    return (lex::string)(lex_t)*this;
  }
  bool is_leaf()const{
    return (*this).index() == 0;
  }
  bool empty()const{
    switch( (*this).index() ){
    case 0: { return std::get<0>(*(base_t *)this).empty(); };break;
    case 1: { return std::get<1>(*(base_t *)this).empty(); };break;
    default: { assert(!"can never get here"); return true; };break;
    }
  }
  static inline std::ostream &write(std::ostream &os, const vertex &t, int indent = 0){
    switch(t.index()){
    case 0: {
      if( std::get<0>(*(base_t *)&t).size()<10 ){
        os << std::get<0>(*(base_t *)&t);
      }else{
        os << "{" << std::get<0>(*(base_t *)&t).front() << " ... /* " << std::get<0>(*(base_t *)&t).size() << " */ ... " <<  std::get<0>(*(base_t *)&t).back() << "}";
      }
    };break;
    case 1: {
      os << std::get<1>(*(base_t *)&t);
    };break;
    }
    return os;
  }
}; // end class vertex

inline std::ostream &operator<<(std::ostream &os, const vertex &o){
  o.write(os, o);
  return os;
}

#define GET(n,i)  \
    auto n()const{ return std::get<i>(*this); } \
    auto& n(){ return std::get<i>(*this); } \
// end define

#define BASE_T std::tuple<path,std::shared_ptr<vertex>>
class vertex_ptr : public BASE_T {
  using base_t = BASE_T;
#undef BASE_T
  GET(path,0)
  GET(vp,1)
  auto v()const{ return *vp(); }
  auto& v(){ return *vp(); }
  inline auto& write(std::ostream &os=std::cout )const{
    os << "{path="<<path()<<" v="<< vp() << ":" << v() << "}";
    return os;
  }
}; // end class vertex_ptr

} // end namespace qtl
