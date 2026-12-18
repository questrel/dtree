#pragma once
//#define _LIBCPP_BEGIN_NAMESPACE_STD namespace std{
//#define _LIBCPP_END_NAMESPACE_STD }
#include "out.h"
#include "interval.h"
//#include <strstream>
#include <cmath>
#include <functional>
#include <type_traits>
#include <typeinfo>
#include <optional>
#include "operators.h"
#include "../re_and/re_interval.h"
namespace qtl{
  // PHASE2 B1 §43 test hook: counts invocations of the "COUNT_CALLS" functab
  // entry (registered below, alongside ABS/NUMERIC_TO_STRING/PRINT). Lives
  // at namespace scope, not as a template-class static, so store.h's test
  // section can read/reset it without naming operation<V,V1>'s template
  // arguments. functab is `static const` (a compile-time table), so a
  // test-only entry has to be baked into the header rather than registered
  // at runtime from the test block -- harmless in production, it is just
  // one more unused function name unless a test calls it by name.
  inline unsigned long count_calls_counter = 0;
  enum class op{
#define X(n,a,o,f,p,c) n,
    OP_TABLE
#undef X
}; // end class op
  // the last column of OP_TABLE, see operators.h
  enum class range_capability{ prunes, transparent, opaque };
  constexpr range_capability capability(op o){
    switch( o ){
#define X(n,a,o_,f,p,c) case op::n: return range_capability::c;
    OP_TABLE
#undef X
    }
    return range_capability::opaque;
  }
  //  template< class C>
  //class tree;

// lazyvec: lazy transform over a container. Predates std::ranges/views::transform.
// Has two function slots:
//   p — per-element transform (analogous to views::transform)
//   f — whole-vector reduce (no direct std::ranges equivalent; preserve if modernising)
// The const_iterator applies p on dereference, deferring the transform until needed.
template<class A,template<typename...> typename V=std::vector,class P=A>
class lazyvec{
   const V<P>& v;
   public:
   std::function<A(const lazyvec&)>f=[this](const lazyvec<A,V,P>&v){ TRACE( std::cerr << "uninitialized " << __PRETTY_FUNCTION__ << '\n'; ) return A(); };
   std::function<A(const P&)>p=[this](const P&p){
     if constexpr ( std::is_convertible_v<P,A> ){
	 return p;
       }else{
        NOTRACE( std::cerr << "uninitialized " << __PRETTY_FUNCTION__ << '\n'; ) 
        return P();
      }
   };
   class const_iterator{
     const lazyvec& _;
     public:
     typename V<P>::const_iterator p;
     const_iterator(const lazyvec &v,typename V<P>::const_iterator p):_(v),p(p){}; 
     A operator *()const{ return _.p(*p); }
     operator A()const{ return _.p(*p); }
     bool operator !=(const const_iterator &r)const{ return p!=r.p; }
     const_iterator operator ++(){ ++p; return *this; }
     const_iterator operator ++(int){ auto t=*this; ++p; return t; }
   };
   lazyvec(const V<P>&v):v(v){}
   lazyvec(const V<P>&v,std::function<A(const P&)>f):v(v),f(f){}
   //it operator[](int i)const{ return it(*this,&v[i]); }
   A operator[](int i)const{ return p(v[i]); }
   const_iterator begin()const{ return const_iterator(*this,v.begin()); }
   const_iterator end()const{ return const_iterator(*this,v.end()); }
   size_t size()const{ return v.size(); }
   bool empty()const{ return v.empty(); }
   void push_back(const P&p){ v.push_back(p); }
   operator V<A>()const{
     V<A> ret;
     for( auto x:v ){
       ret.push_back(x);
     }
     return ret;
   }
}; // end class lazyvec

template<class A,template<typename...> typename V=std::vector,class P=A>
class vec{
    public:
    vec(){ }
    const V<P> &p;
    std::function<A(const P &)>a=[this](const P&p){ NOTRACE(std::cout << "uninitialized f " << "(" << v << ")" << std::endl; ) return A(); };
    class it{
      const vec& v;
    public:
      const P *i;
      it(const vec &v,const P *i):v(v),i(i){ NOTRACE( std::cout << __PRETTY_FUNCTION__ << std::endl; ) }
      A operator *(){ return v.a(*i); }
      operator A(){ return v.a(*i); }
    }; // end class it
    const it begin(){ return it(this,p.begin()); }
    const it end(){ return it(this,p.end()); }

    std::function<it(int)>at=[this](int i){ return a(p[i]); };

    A operator[](int i)const{ return *at(i); }

    vec(const V<P>&p,std::function<A(const P&)>a):p(p),a(a){}

    operator std::vector<A>(){
      std::vector<A> ret;
      for( auto x:p ){
	ret.push_back(f(x));
      }
      return ret;
    }
  }; // end class vec<A,V,P>;

#if 0
#ifdef __clang__
 template<class A,class C,class... Args>
 vec<A,C> _vec( A(C::*f)( const vec<A,C>&,Args...) ){ vec<A,C> v; return v; }
#else
 template<class A,class C,class... Args>
 vec( A(C::*f)( const vec<A,C>&,Args...) ) ->  vec<A,C> ;
#endif
#endif

  template<class C>
  class tree:public C{
  public:
   using base_t=C;
   using base_t::base_t;
   //    template<class A,class... Args>
   //    vec<A,C> vector( A(C::*f)( const vec<A,C>&,Args...) ){ vec<A,C> v; return v; }

    std::vector<tree>branches;
    template<class A, class... Args>
      A recurse( A(C::*f)(const std::vector<A>&,/*const*/ Args...)const ,/*const*/ Args... args)const{
            NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	    std::vector<A> r;
	    r.reserve(branches.size());
	    for( const auto &b:branches ){ // by reference: a copy here copied the whole subtree on every evaluation
#if 1
	      /*NO*/TRACE( std::cerr << ""; )
#else
	      NOTRACE( std::cerr << __LINE__ << '\n'; )
#endif
	      r.push_back( (b).template recurse<A,Args...>(f,args...) );  
            }
#if 1
            /*NO*/TRACE( std::cerr << ""; )
#else
            NOTRACE( std::cerr << __LINE__ << '\n'; )
#endif
	      NOTRACE( std::cerr << *this << "->*f" << r << ",args...)" << '\n'; )
	    return (this->*f)(r,args...);
    }
    template<class A,class... Args>
      A recurse( A(C::*f)(const lazyvec<A>&,Args...) , Args... args )const{
      lazyvec<A,std::vector,tree> r(
          this->branches,
          [f,args...](const tree &e){
	    NOTRACE( std::cerr << __LINE__ << '\n'; )
	    return e.template recurse<A,Args...>(f,args...);
          }
       );
       NOTRACE( std::cerr << __LINE__ << '\n'; )
       return (this->*f)(r,args...);
     }

#if 0
     template<class A,class... Args>
      A recurse( A(C::*f)(Args...), Args... args )const{
       NOTRACE( std::cerr << __LINE__ << '\n'; )
	std::vector<A> b;
       for( auto x:ret.branches ){
	 b.push_back(x.template recurse<A,Args...>(f,args...);
       }
       return {(this->*f)(b,args...),b}
     }
#endif

    // PHASE2 B1 (ARCH §7 / DESIGN_NOTES §35): the "static analysis pass"
    // that decides which nodes are safe to memoize via C::memo. A node is
    // constant iff it and every descendant contain no op::column, no
    // unresolved op::name, and no op::function call to an impure (or
    // unknown) function -- see operation::eval()'s use of C::constant_subtree
    // and the Xfunc/functab `pure` flag above.
    //
    // Written here (generic tree<C>, not optree) because it needs direct
    // access to `branches`, which only tree<C> has -- but the switch below
    // is unavoidably domain-specific (op::column/op::name/op::function,
    // C::functab); tree<C> is, in practice, only ever instantiated with
    // C=operation<V,V1> (see CODEBASE_GUIDE.md's "awkward partition" note),
    // so this mirrors the existing precedent (optree::bind/hints are
    // equally domain-specific) rather than introducing a new one.
    //
    // Called lazily from optree::eval() (once per top-level eval() entry
    // point) rather than plumbed through bind()/every ctor: not every tree
    // reaches eval() via bind() first (e.g. store.h's §38b constructs and
    // evaluates a bare qtl::expr directly), and computing it here needs no
    // new call sites elsewhere. Idempotent per node (guarded by
    // constant_subtree already having a value) and safe against
    // tree<C>::recurse()'s copy-by-value branch iteration (see `recurse`
    // above: since this runs *before* recurse() copies `branches` out, it
    // mutates the flag on the real, persisted branch objects, and later
    // copies simply carry the already-computed bool along like any other
    // field). One accepted conservative case: an unresolved op::name is
    // judged non-constant "at the moment this runs" and that judgment is
    // then permanent for this node object -- it only forgoes memoizing
    // op::name nodes, never a correctness risk (see operation::eval()'s
    // `memoizable` check, which requires both constant_subtree and memo).
    bool compute_constant_subtree()const{
      if( this->constant_subtree.has_value() ){ return *this->constant_subtree; }
      bool c=true;
      for( auto const &b:this->branches ){
        c = b.compute_constant_subtree() && c;
      }
      switch( this->o ){
      case qtl::op::column:{ c=false; };break;
      case qtl::op::name:{ c = c && this->cachevalue.has_value(); };break;
      case qtl::op::function:{
        bool pure=false;
        if( this->identifier ){
          if( auto p=C::functab.find(*this->identifier); p!=C::functab.end() ){ pure=p->second.pure; }
        }
        c = c && pure;
      };break;
      default:{ };break;
      }
      this->constant_subtree=c;
      return c;
    }

#if 1
 tree(const tree&t):branches(t.branches),C((C)t){
      NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << t << ")" << '\n'; )
    }
#endif
    //using C::C;
    tree(){};
    tree(const C &c,const std::vector<tree> &b={}):C(c),branches(b){
	NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << c << ", ";
	       std::cerr << "{" ;
    	      for( auto b:branches ){
		std::cerr << b << "\n";
              }
	       std::cerr << "}" ;
	       std::cerr << ")" << '\n'; )
      }

friend std::ostream& operator<<(std::ostream& os, const tree &o){
   qtl::ios_base::fmtflags f;
   os >> f;  
   std::string t=qtl::type_name<decltype(o)>(f.verbosity);
   os << (C)o;
   if( o.branches.size() ){
     os << "branches{\n";
     for( auto b:o.branches ){
       os << "  " << b << "\n";
    }
    os << "}\n";
   }
   return os;
 }

 }; // end class tree


     template<class V=qtl::interval, class V1=/*std::vector<V>*/intvec<lex::scalar>>
class operation{
  public:
  using operand_t=V;
  enum op o=(enum op)-1;
    // ARCH §7 / PHASE2 B1: `cachevalue` keeps its historical name and role --
    // it is the *binding* slot (op::lit ctor value, identifier/symbol
    // resolution written by the Xname/Xlit dispatch macros, hints()'s read
    // of a literal operand). Renaming it was considered (per the plan) but
    // it is read/written at 50+ sites across tree.h/expr.h/store.h/path.h;
    // over the >25-site threshold the plan sets for a mechanical rename, so
    // per the plan's fallback rule the name stays and only new slots are
    // added below: `memo` is the *evaluation-result* cache (distinct role),
    // gated by `constant_subtree` instead of the old ad hoc
    // `!cachevalue || !v.empty()` guard -- see operation::eval() and
    // optree::compute_constant_subtree().
    std::optional<operand_t> mutable cachevalue;
    std::optional<operand_t> mutable memo;
    // Tri-state: nullopt = not yet analyzed. Computed once per node by
    // optree::compute_constant_subtree() (walked from optree::eval()) and
    // then stable for the lifetime of this node object -- see that method
    // for why "unresolved op::name -> not constant, permanently" is a safe
    // (merely conservative) approximation given the tree's copy-on-recurse
    // semantics.
    std::optional<bool> mutable constant_subtree;
    std::optional<std::string> identifier;
    using symbol_table=std::map<std::string,operand_t>;
    std::optional<symbol_table> sym;
    // F10c: named outside Xsearch/Xmatch's macro bodies below because a
    // bare `std::map<std::string,qtl::nfa>` inside those bodies confuses
    // the preprocessor -- the comma inside `<...>` looks like a macro
    // argument separator to T(n,o,f), which those bodies expand into ("too
    // many arguments provided to function-like macro invocation").
    using nfa_cache_t=std::map<std::string,qtl::nfa>;
    operator operand_t()const{ 
      if( cachevalue ){ return *cachevalue; }
      WARN( qtl::warn() << "warning: control may reach end of non-void function\n"; );
      return operand_t();
    }
  struct ps:public std::string{
    int precedence;
    public:
     ps(const std::string &s,int p):std::string(s),precedence(p){}
     ps(const std::string &s,const operation &o):std::string(s),precedence(optable[o.o].precedence){}
  };
    struct methods{
      operand_t(*eval)(/**/const operation &t,/**/const lazyvec<operand_t>&,const symbol_table &,const /**/V1/**/ /*std::vector<V>*/&);
      ps(*stringify)(const operation &t,const std::vector<ps> &v);
      std::string name;
      int arity;
      int precedence;
      methods(
	      operand_t(*eval)(/**/const operation &t,/**/const lazyvec<operand_t>&,const symbol_table &,const /**/V1/**/ /*std::vector<V>*/&),
              ps(*stringify)(const operation &t,const std::vector<ps> &v),
              const std::string &name,
              int arity,
              int precedence
	      ):eval(eval),stringify(stringify),name(name),arity(arity),precedence(precedence){}
    };
  inline int precedence()const{
    return optable.at(o).precedence;
   }
    operand_t static inline pow(const operand_t a, const operand_t b){
      if constexpr ( std::is_arithmetic_v<operand_t> ){
         return std::pow(a,b);
      }else{
	std::cerr << __PRETTY_FUNCTION__ << " not implemented\n";
	return a;
      }
    }
  operand_t static inline fact(/*const operation &t,*/ const operand_t &a){
    if constexpr ( std::is_arithmetic_v<operand_t> ){
         return std::tgamma(a+1);
      }else{
	std::cerr << __PRETTY_FUNCTION__ << " not implemented\n";
	return a;
      }
  }
  operand_t static inline fact(/*const operation &t,*/ std::vector<operand_t> &v){
    return fact(v[0]);
  }
    //    V operator^(const V&a, const V&b){
    //      return std::pow(a,b);
    //    }
    //    V eval(const std::vector<tree<operation>*>&v)const{

  template<typename... S_>
  operand_t eval(const std::vector<operand_t> &v,const S_&... s_)const{
        // PHASE2 B1 (ARCH §7 / DESIGN_NOTES §35): memoization is gated by
        // the structural `constant_subtree` flag, not the old ad hoc
        // `!cachevalue || !v.empty()` guard (F3's bug lived exactly in this
        // guard being narrowed to `!cachevalue` while Xfunc kept writing
        // unconditionally). `constant_subtree` is set by
        // optree::compute_constant_subtree() before recurse() reaches this
        // node; if it's still unset (nullopt) here -- e.g. operation::eval()
        // reached directly without going through optree::eval() -- treat as
        // "not proven constant" and never memoize, the safe default.
        const bool memoizable = constant_subtree && *constant_subtree;
	if( !(memoizable && memo) ){
	  if( o == op::greater ){
           NOTRACE( std::cout << __PRETTY_FUNCTION__ << '\n'; )
           NOTRACE( std::cout << "optable.at(" << (int)o << ").eval)(" << *this << "," << v << ",s_...)" << 'n'; )
	  }
	  if( auto t=(*optable.at(o).eval)(*this,v,s_...); t.is_null() ){
	     return t;
          }else{
	    NOTRACE( std::cout << "=" << t << '\n'; )
	    if( memoizable ){ memo=t; }
	    NOTRACE( std::cout << __LINE__ << '\n'; )
	    return t;
          }
        }else{
          NOTRACE( std::cout << __PRETTY_FUNCTION__ << '\n'; )
	  NOTRACE( std::cerr << "memo=" << *memo << '\n'; )
          return *memo;
        }
  }

  // Note: ob moved outside class to avoid incomplete type issue in C++17
#if 0
  ob bind(const std::vector<ob>&o,const std::map<std::string,operation>&b){
    if( auto t=(o==op::name&&identifier?b.at(o):b.end())!=b.end() ){
      return {t.second,true};
    }
    bool b=false;
    for( auto x:o ){
      b |= x;
    }
    return {*this,b};
  }
#endif
      //      template< class I=typename  std::vector<V>::const_iterator>
      //      V evalit( I it){
    //     template<class T=const vec<V>&>
    //       V evalit( T v ){
    operand_t evalit( const vec<operand_t> &v ){
      std::vector<operand_t>r;
      for( auto i=0;i<optable.at(o).arity;++i ){
	    r.push_back(v[i]);
      }
	       NOTRACE( std::cout << r << std::endl; );
	     return (optable.at(o).eval)(*this,r);
    }

/**/template<typename Vec=std::vector<operand_t>>
static V nary(const V &v0, V(*f)(const V&,const V&),Vec &v){
    NOTRACE(  std::cerr << __PRETTY_FUNCTION__ << '\n'; )
      V ret=v0;
      bool first=true;
      for( auto x:v ){
	  ret = first?x:f(ret,x);
	  first=false;
      }
      return ret;
}

operand_t  make_interval(const operand_t &a, const operand_t &b){
  return interval(a.l(),b.l());
}

#if 1
#define T(n,o,f) \
  template<typename V0=std::vector<operand_t>/**/, typename V2=std::vector<operand_t>/**/> \
 static inline operand_t eval_ ## n(const operation &t,const V0 &v,const symbol_table &syms={},const V2 /*std::vector<operand_t>*/ &cols={}){ \
 NOTRACE( std::cerr << __PRETTY_FUNCTION__  << std::endl; ) f \
}
#else
  //#define T(n,o,f)			       \
  // template<typename Vec=std::vector<operand_t>>			\
  // static inline operand_t eval_ ## n(const operation &t,const Vec &v,const symbol_table &syms={},const std::vector<operand_t> &cols={}){ \
  //    NOTRACE( std::cerr << __PRETTY_FUNCTION__  << std::endl; ) f	\
  // }
#endif
#if 0
#define X0(n,o)  T(n,o,					      \
  NORACE( std::cout << __PRETTY_FUNCTION__  << std::endl; ); \
		   if( !t.cachevalue ){				      \
		       NOTRACE( std::cerr << "!t.cachevalue" << '\n'; ) \
		     if( op::n==op::name ){    \
		       NOTRACE( std::cerr << "op::n==op::name" <<  t.identifier << '\n'; ) \
		       NOTRACE( std::cerr <<   *t.identifier << '\n'; ) \
                       if( auto p=syms.find(*t.identifier); p!=syms.end() ){ \
    		         NOTRACE( std::cerr << "__LINE__" << '\n'; ) \
    		         NOTRACE( std::cerr << p->second << '\n'; ) \
			 t.cachevalue = p->second;	\
                       }else{ \
                         std::cerr << *t.identifier << " undefined\n";  \
		         t.cachevalue = V(nullptr); \
		       } \
                     }else{						\
		       std::cerr << "don't know how to evaluate op::" << #n << '\n'; \
		       t.cachevalue = V(nullptr); \
		     } \
                   } \
		   NOTRACE( std::cerr << "__LINE__" << '\n'; ) \
                   return *t.cachevalue; \
 )
#endif
#define X1(n,o)  T(n,o, return operation::n((operand_t)(v[0])); )
#define X01(n,o) T(n,o, return std::n<operand_t>()((operand_t)(v[0])); )
#define X2(n,o)  T(n,o, using namespace std; return ((operand_t)(v[0]) o (operand_t)(v[1])); )
#define X02(n,o) T(n,o, NOTRACE( std::cerr << __PRETTY_FUNCTION__  << " X02\n"; ) return n()((operand_t)(v[0]),(operand_t)(v[1])); )
#define X002(n,o)  T(n,o, NOTRACE( std::cerr << __PRETTY_FUNCTION__  << " X002\n"; )  \
  /*return operation::nary((V)n ## _identity,&std::n<operand_t>::operator(),v ); */ \
     V ret=(operand_t)n ## _identity;			\
  bool first=true; \
  for( auto x:v ){ \
    ret = first?x:std::n()(ret,x);		\
    first=false; \
  } \
  return ret; \
)
#define Xlit(n,o)  T(n,o,					      \
  NOTRACE( std::cout << __PRETTY_FUNCTION__ << __LINE__ << std::endl; ); \
		   if( !t.cachevalue ){ \
                         std::cerr << *t.identifier << " undefined\n";  \
			 return V(nullptr); \
                   } \
                   return *t.cachevalue; \
)
#define Xcolumn(n,o)  T(n,o,					      \
  NOTRACE( std::cout << __PRETTY_FUNCTION__ << __LINE__ << std::endl; ); \
  unsigned long c = std::stoul(*t.identifier); \
  if( c < cols.size() ){ \
    return cols[c]; \
  }else{ \
    return  V(nullptr); \
  } \
)
#define Xname(n,o)  T(n,o,					      \
  NOTRACE( std::cout << __PRETTY_FUNCTION__ << __LINE__ << std::endl; ); \
		   if( !t.cachevalue ){ \
		       NOTRACE( std::cerr << "!t.cachevalue" << '\n'; ) \
			 NOTRACE( std::cerr << "t.identifier=" << (bool)t.identifier << '\n'; ) \
			 NOTRACE( std::cerr <<   t << '\n'; ) \
                       if( auto p=syms.find(*t.identifier); p!=syms.end() ){ \
    		         NOTRACE( std::cerr << "find" << '\n'; ) \
			 NOTRACE( std::cerr << "p->second=" << p->second << '\n'; ) \
			 t.cachevalue = p->second;	\
    		         NOTRACE( std::cerr << "*t.cachevalue=" << *t.cachevalue << std::endl; ) \
                       }else{ \
                         std::cerr << *t.identifier << " undefined\n";  \
		         return V(nullptr); \
		       } \
                   } \
		      /**/NOTRACE( std::cerr << "return " << *t.cachevalue << std::endl; ) \
                   return *t.cachevalue; \
 )

    // PHASE2 B1 (ARCH §7): functab entries carry a `pure` flag alongside the
    // callable -- `constant_subtree` (see optree::compute_constant_subtree)
    // only lets a functab call memoize (fold into the "constant subtree"
    // rule) when the function is pure. PRINT has an observable side effect
    // (writes to qtl::cout) every call and must never be memoized away;
    // ABS/NUMERIC_TO_STRING are ordinary pure computations.
    struct functab_entry{
      std::function<operand_t(const std::vector<operand_t>&)> fn;
      bool pure;
    };
// all the digits of a number: plain notation for moderate sizes, else d.ddde±n
static inline std::string decimal_text(const lex::number &x){
  const lex::number::sem d=(lex::number::sem)x;
  const std::string sign=d.s<0?"-":"";
  if( d.is_inf() ){ return sign+"inf"; }
  if( d.m.empty() ){ return "0"; }
  const int digits=(int)d.m.size();
  if( d.e>=0 && d.e<34 ){ // positional, integer part first
    if( d.e+1>=digits ){ return sign+d.m+std::string(d.e+1-digits,'0'); }
    return sign+d.m.substr(0,d.e+1)+"."+d.m.substr(d.e+1);
  }
  if( d.e<0 && d.e>=-7 ){ return sign+"0."+std::string(-d.e-1,'0')+d.m; }
  return sign+d.m.substr(0,1)+(digits>1?"."+d.m.substr(1):"")+"e"+std::to_string(d.e);
}

inline static const std::map<std::string,functab_entry>functab={
       {"ABS",{[](const std::vector<operand_t> &v){
          if( v.size()==0 ){
	    return operand_t();
          }
	  return operand_t::abs(v[0]);
	 }, /*pure=*/true}},
       {"NUMERIC_TO_STRING",{[](const std::vector<operand_t> &v){
          std::stringstream s;
	  int i=0;
	  for( auto x:v ){
	    if( i++ ){ s << ", "; }
	    if( x.is_point() ){
              s << decimal_text(x.l().value());
            }else{
	      if( !x.l().is_inf()||x.u().is_inf() ){
		s << decimal_text(x.l().value()) << ((lim)x.l().ma()==infi?" <=":" <");
              }
  	      s << " x::x ";
	      if( !x.u().is_inf()||x.l().is_inf() ){
                s <<  ((lim)x.u().ma()==infi?"< ":"<= ") << decimal_text(x.u().value());
	      }
	    }
	  }
          return operand_t(std::string(s.str()));
       }, /*pure=*/true}},
       {"PRINT",{[](const std::vector<operand_t> &v){
	   int i=0;
	   auto sep="";
	   qtl::cout << "{ ";
	   for( auto x:v ){
	     qtl::cout << sep;
	     qtl::cout << x;
	     sep = ", ";
	   }
	   qtl::cout << "}\n";
	   return kleen::T;
	}, /*pure=*/false}},
       // PHASE2 B1 §43 test hook: pure (no observable side effect other than
       // the counter, which is test-only instrumentation, not program state)
       // -- so a nullary call, or a call whose args are themselves all
       // constant, is a constant_subtree and memoizes; a call with a
       // non-constant (e.g. column) arg does not. See store.h §43.
       {"COUNT_CALLS",{[](const std::vector<operand_t> &v)->operand_t{
          ++qtl::count_calls_counter;
          return v.empty() ? operand_t(0) : v[0];
       }, /*pure=*/true}},
};

// PHASE2 B1: Xfunc no longer does its own cachevalue-keyed caching (that
// was F3's bug -- see operation::eval() above). Memoization for constant
// (pure-function-of-constant-args) calls now happens once, uniformly, in
// operation::eval() via `memo`/`constant_subtree`; Xfunc just looks up and
// calls the function every time it is actually invoked.
#define Xfunc(n,o) T(n,o,					      \
                       if( auto p=functab.find(*t.identifier); p!=functab.end() ){ \
			 return (p->second.fn)(v); \
                       }else{ \
                         std::cerr << "unknown function " << *t.identifier << "()\n";  \
		         return V(nullptr); \
		       } \
 )
 
#define Xpreop(n,o)  T(n,o, if( v[0].is_null() ) return v[0]; return o(operand_t)(v[0]); )
// logical_not: in the kleen domain, like Xlogical
#define Xlnot(n,o)  T(n,o, if( v[0].is_null() ) return v[0]; return V(!(qtl::kleen)(operand_t)v[0]); )
#define Xin2(n,o)  T(n,o, return ((operand_t)(v[0]) o (operand_t)(v[1])); )
// F10c: Xsearch/Xmatch previously called qtl::regex_to_nfa(pat_) -- a fresh
// parse + Thompson-construction -- on every single row/vertex evaluation.
// Each macro keeps a function-local static cache keyed by pattern string,
// so a given pattern is compiled once and reused for the rest of the query
// (and across queries, for the process lifetime). Not thread-safe -- this
// engine is single-threaded (see CODEBASE_GUIDE.md) -- a concurrent caller
// would race on the map insert; note this if the engine is ever threaded.
#define Xsearch(n,o) T(n,o, \
  if( v[0].is_null() || v[1].is_null() ) return V(nullptr); \
  if( !v[0].is_point() || !v[1].is_point() ) return V(nullptr); \
  std::string s_   = (std::string)v[0].l().value(); \
  std::string pat_ = (std::string)v[1].l().value(); \
  try { \
    static nfa_cache_t nfa_cache_; \
    auto c_ = nfa_cache_.find(pat_); \
    if( c_ == nfa_cache_.end() ){ c_ = nfa_cache_.emplace(pat_, qtl::regex_to_nfa(pat_)).first; } \
    return V(qtl::nfa_search(c_->second, s_) ? kleen::T : kleen::F); \
  } catch(...) { return V(nullptr); } \
)
#define Xmatch(n,o) T(n,o, \
  if( v[0].is_null() || v[1].is_null() ) return V(nullptr); \
  if( !v[1].is_point() ) return V(nullptr); \
  std::string pat_ = (std::string)v[1].l().value(); \
  static nfa_cache_t nfa_cache_; \
  const qtl::nfa *cn_ = nullptr; \
  try { \
    auto c_ = nfa_cache_.find(pat_); \
    if( c_ == nfa_cache_.end() ){ c_ = nfa_cache_.emplace(pat_, qtl::regex_to_nfa(pat_)).first; } \
    cn_ = &c_->second; \
  } catch(...) { return V(nullptr); } \
  if( !v[0].is_point() ) { \
    try { \
      std::string lo_ = v[0].l().is_inf() ? "" : (std::string)v[0].l().value(); \
      std::string hi_ = v[0].u().is_inf() ? "" : (std::string)v[0].u().value(); \
      /* ±ε boundary encoding: closed [a = a-ε (ma<0); closed b] = b+ε (ma>0) */ \
      bool locl_ = v[0].l().is_inf() || (int)v[0].l().ma() < 0; \
      bool hicl_ = !v[0].u().is_inf() && (int)v[0].u().ma() > 0; \
      return V(qtl::nfa_intersects_interval(*cn_, lo_, hi_, locl_, hicl_) \
               ? kleen::U : kleen::F); \
    } catch(...) { return V(nullptr); } \
  } \
  std::string s_   = (std::string)v[0].l().value(); \
  try { \
    return V(qtl::nfa_match(*cn_, s_) ? kleen::T : kleen::F); \
  } catch(...) { return V(nullptr); } \
)
#define Xright2(n,o)  Xin2(n,o)
#define Xleft_(n,o)  T(n,o, NOTRACE( std::cerr << __PRETTY_FUNCTION__  <<'\n'; )  \
  if( v.size()==0 ){ \
    return operand_t(n ## _identity);		\
  } \
  for( auto x:v ){ if( ((operand_t)x).is_null() ) return (operand_t)x; } /* null in, null out */ \
  V ret=v[0]; \
  bool first=true; \
  for( auto x:v ){ \
    if( first ){ \
      first=false; \
    }else{ \
      ret = (operand_t)std::n<V>()(ret,x);		\
    } \
  } \
  return ret; \
)
// Xlogical: logical_and / logical_or evaluated in the kleen domain.
// The interval operator&&/|| are SET ops (intersection/union), and
// std::logical_and<V> returns bool via operator bool (U counts as true) —
// both collapse three-valued truth, so conjunction predicates always
// evaluated U and matched nothing.  kleen's &&/|| (bool.h) preserve it.
#define Xlogical(n,o) T(n,o, \
  if( v.size()==0 ){ \
    return operand_t(n ## _identity);		\
  } \
  qtl::kleen k_=(qtl::kleen)(operand_t)v[0]; \
  bool first_=true; \
  for( auto x:v ){ \
    if( first_ ){ \
      first_=false; \
    }else{ \
      k_ = k_ o (qtl::kleen)(operand_t)x; \
    } \
  } \
  return V(k_); \
)

#define Xinterval(n,o) T(n,o, return interval(((operand_t)(v[0])).l(), ((operand_t)(v[1])).l() ); )

#define X(n,a,o,f,p,c) X ## f(n,o)
#if 0
template<typename Vec=std::vector<operand_t>> static inline operand_t eval_multiplies(const operation &t,const Vec &v){
  V ret=(operand_t)multiplies_identity; 
    bool first=true;
    for( auto x:v ){
      ret = first?x:std::multiplies()(ret,x);
      first=false; 
    } 
    return ret;
}
#else
    OP_TABLE
#endif
#undef T
#undef X
#undef X0
#undef X01
#undef X1
#undef X02
#undef X002
#undef X2

 static inline std::string str_lit(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
#if 0
  std::strstream ss;
  ss << *t.cachevalue;
  std::string d(ss.str(),ss.pcount());
  ss.freeze(false);
  //~ss;
  ss.operator~();
#else
 std::stringstream ss;
  ss << *t.cachevalue;
  std::string d(ss.str());
  //  ss.freeze(false);
  //~ss;
//  ss.operator~();
  ss.imbue(std::locale());
//  ~ss();
#endif
  return d;
}
static inline std::string str_column(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
  //  return s + "(" + *t.identifier + ")" ;
  return *t.identifier + "_" + s ;
}
static inline std::string str_name(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
  NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
      return  *t.identifier;
}

static inline std::string str_pre(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
  return s + " " +  par(t.precedence(),v[0]);
}
static inline std::string str_post(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
    return v[0] + s;
}
static inline std::string str_left(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
  NOTRACE( std::cout << __PRETTY_FUNCTION__ << "(" << s << ", " << v << ")" << std::endl; );
  return std::string(par(t.precedence(),v[0]) + s + v[1]);
}
static inline std::string str_right(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
  return v[0]+  s +  "(" + v[1] + ")";
}
  static inline std::string str_non(const operation &t,const std::string& s,const std::vector<std::string>&v={},int precedence=0){
    return v[0] +  s +  v[1];
}
static inline std::string par(bool p,const std::string &s){
      using namespace std::string_literals;
      if( !p ){ return s; }
      return "("s + s + ")"s;
}
static inline std::string par(int precedence,const ps &s,bool a=false){
  return par(precedence-(a?1:0) < s.precedence, (std::string)s);
}
#if 0
template<template<typename...> typename Vec=std::vector>
static inline ps stri_lit(const operation &o, const std::string &s,const Vec<ps> &v){
#else
template<typename Vp=vec<ps>>
static inline ps stri_lit(const operation &o, const std::string &s,const Vp &v){
#endif
#if 0
}
#endif
  std::string t;
{
#if 0
  std::strstream ss;
  ss << *o.cachevalue;
  t=std::string(ss.str(),ss.pcount());
ss.freeze(false);
//  ~ss;
#else
  std::stringstream ss;
  ss << *o.cachevalue;
  t=std::string(ss.str());
  //ss.imbue(std::locale());
  //ss.copyfmt(ss);
#endif
}
  return ps(t,o.precedence());
}
#if 0
template<template<typename...> typename Vec=std::vector>
static inline ps stri_name(const operation &o, const std::string &s,const Vec<ps>&v){
#else
template<typename Vp=vec<ps>>
static inline ps stri_name(const operation &o, const std::string &s,const Vp &v){
#endif
#if 0
}
#endif
  NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
    return  ps(*o.identifier,o.precedence());
}
template<typename Vp=vec<ps>>
static inline ps stri_column(const operation &o, const std::string &s,const Vp &v){
  //  return ps( s+"."+ *o.identifier,o.precedence());
  return ps( *o.identifier + "_" + s,o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_func(const operation &o,const std::string& s,const Vp &v){
  std::string a;
  std::string c;
  for( auto x:v ){
    a += c;
    c=",";
    a += x;
  }
  return ps( *o.identifier + "(" + a + ")" , o.precedence());
}

template<typename Vp=std::vector<ps>>
static inline ps stri_preop(const operation &o,const std::string& s,const Vp &v){
  return ps(s + " " +  par(o.precedence(),v[0]),o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_lnot(const operation &o,const std::string& s,const Vp &v){
  return ps("NOT " + par(o.precedence(),v[0]),o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_interval(const operation &o,const std::string& s,const Vp &v){
  return ps(v[0] + par(o.precedence(),v[1]), o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_post(const operation &o,const std::string& s,const Vp &v){
  return ps(v[0] + s,o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_left_(const operation &o,const std::string& s,const Vp&v){
  std::string ret;
  std::string s0;
  for( auto x:v){
    ret += s0+par(o.precedence(),x,true);
    s0=s;
  }
  return ps(ret,o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_logical(const operation &o,const std::string& s,const Vp&v){
  return stri_left_(o,s,v);
}
template<typename Vp=std::vector<ps>>
static inline ps stri_right2(const operation &o,const std::string&s,const Vp &v){
  return ps(par(o.precedence(),v[0],true) +  s +  par(o.precedence(),v[1]),o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_in2(const operation &o,const std::string& s,const Vp &v){
  return ps(par(o.precedence(),v[0]) +  s + par(o.precedence(),v[1]),o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_search(const operation &o,const std::string& s,const Vp &v){
  return ps(par(o.precedence(),v[0]) + " " + s + " " + par(o.precedence(),v[1]),o.precedence());
}
template<typename Vp=std::vector<ps>>
static inline ps stri_match(const operation &o,const std::string& s,const Vp &v){
  return ps(par(o.precedence(),v[0]) + " " + s + " " + par(o.precedence(),v[1]),o.precedence());
}

#if 0
#define X(n,a,o,f,p) {\
      op::n, \
      /*methods*/{ \
        /*eval*/ eval_ ## n, \
	  /*stringify*/ [](const operation &t,const std::vector<ps>&v){	\
	  return operation::stri_ ## f(t,std::string(#o),v);	\
        },\
	/*name*/ #o, \
        /*arity*/a, \
        /*precedence*/(int)op::p \
     } \
},
inline static const std::vector<methods> tmp={
  //OP_TABLE
};
#undef X
#endif

 inline static const  std::map<enum op,struct methods>optable{
#define X(n,a,o,f,p,c) {\
      op::n, \
      /*methods*/{ \
        /*eval*/ eval_ ## n, \
	  /*stringify*/ [](const operation &t,const std::vector<ps>&v){	\
	  NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )		\
	  NOTRACE( std::cerr << "stri_" << #f << "(" << #o << ")" <<  '\n'; ) \
	  return operation::stri_ ## f(t,std::string(#o),v);	\
        },\
	/*name*/ #o, \
        /*arity*/a, \
        /*precedence*/(int)op::p \
     } \
},
#if 0
    std::pair<enum op,struct methods>(
       op::lit, 
       methods(
         eval_lit,
	   [](const operation &t,const vec<ps>&v){ 
	   /*   	     vec<ps>p(
               v,
               [](const std::string &s,const operation &o){
		 return ps(s,o.precedence());
               }
            );
	   */
	    return stri_lit(t,std::string(""),v);
         },
	   "", /*name*/
	     0,  /*arity*/
	     (int)op::lit /* precedence*/
	       )
				      ),
#endif
#if 0
      {op::multiplies,
	  {
	    eval_multiplies,
            [](const operation &t,const std::vector<ps>&v){ return operation::stri_left(t,std::string("*"),v); },
	    "*",
	      002,
	      (int)op::lit
	  }
      },
#else
      OP_TABLE
#endif
#undef X
     };
    //    template<class T=const vec<std::string,operation>&>
    //    std::string stringify( T v){
  //  template<template<typename...> typename Vec=std::vector>
  ps stringify(const std::vector<ps>&v)const{
    NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )	\
      if( (int)o<0 ){  ps(" invalid expr ",0); }
    return (*optable.at(o).stringify)(*this,v);
  }
#if 0
  ps stringify(const vec<ps>&v){
    return (*optable.at(o).stringify)(*this,v);
  }
#endif
  operation(){}
  operation(enum op o):o(o){
	    NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << (int)o << ")"; )
  }
#if 1
      operation(enum op o,const V& v):o(o),cachevalue(v){
	    NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << (int)o << ", " << v << ")\n"; )
	    if constexpr ( std::is_base_of_v<std::string,decltype(v)> ){
		NOTRACE( std::cerr << "v:id\n" );
		identifier=v;
	    }
	    if( o==op::name ){
		NOTRACE( std::cerr << "o:id\n" );
		if constexpr( std::is_convertible_v<V,std::string> ){
		  identifier=v;
		}else{
		  std::cerr << "don't know how to make " << qtl::type_name<V>() << " into an identifier\n";
		}
	    }
       }
       operation(enum op o,const std::string& s):o(o){
	    NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(";
		   std::cerr << (int)o << ", " << s << ")\n"; )
	    switch( o ){
	    case op::lit:{ 
	      if constexpr( std::is_assignable_v<decltype(cachevalue),decltype(s)> ){
                  cachevalue=s;
	      }else{
		std::cerr << "don't know how to make " << s << " into a literal\n";
	      }
            };break;
	    case op::name:{ identifier=s; };break;
	    default:{  identifier=s; };break;
            }
       }
#else       
       operation(enum op o,const std::string& s):o(o){
	    NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(";
		   std::cerr << (int)o << ", " << s << ")\n"; )
	    switch( o ){
	    case op::lit:{ cachevalue=s; };break;
	    case op::name:{ identifier=s; };break;
	    default:{  std::cerr << (int)o << ": don't know what to do with " << s << "\n"; };break;
            }
       }
#endif
friend std::ostream& operator<<(std::ostream& os, const operation &op){
   qtl::ios_base::fmtflags f;
   os >> f;  
   std::string t=qtl::type_name<decltype(op)>(f.verbosity);
   //   t="";
     os << t << "{";
   os<< "op=" ;
   os << (int)op.o;
   if( optable.count(op.o) ){
     os << ":" << optable.at(op.o).name;
   }
   os << ", ";
   if( op.cachevalue ){
       os << "V=";
       os  /* << qtl::setverbose(qtl::ios_base::fmtflags::show_cache) */ <<  *op.cachevalue;
       if( op.cachevalue->is_point() ){
         os << "=" << op.cachevalue->l().value().raw();
       }
       os <<  ", ";
    }
   if( op.identifier ){ os << "id=" << *op.identifier << ", "; }
   os << "}";
   return os;
 }

 }; // end class operation

// ob class moved outside operation to avoid incomplete type issue in C++17
template<class V=qtl::interval, class V1=intvec<lex::scalar>>
class ob:public operation<V,V1>{
  public:
  using base_t = operation<V,V1>;
  bool b=false;
  ob(const operation<V,V1> &o,bool b=false):base_t(o),b(b){}
  operator operation<V,V1>()const{ return (operation<V,V1>)*this; }
  operator bool()const{ return this->b; }
}; // end class ob;

// Forward declaration for ob_expr
template<typename V, typename V1> class ob_expr;

template<typename V=qtl::interval,typename V1=/*std::vector<V>*/intvec<lex::scalar>>
#define BASE_T tree<operation<V,V1>>
class optree:public BASE_T{
 using base_t=BASE_T;
#undef BASE_T
 using OP=operation<V,V1>;
 public:
 // using value_type=optree;
 using base_t::base_t;
 // optree(const base_t &o):base_t(o){}
 // optree(const OP &o):base_t(o){}
 optree(const OP &o,const std::vector<optree> &vo={}):base_t(o){
   for( auto i:vo ){
     this->branches.push_back(static_cast<const base_t&>(i));
   }
 }
 optree(enum op o,const std::vector<optree> &vo={}):base_t(OP(o)){
   for( auto i:vo ){
     this->branches.push_back(static_cast<const base_t&>(i));
   }
 }
// optree(enum op o,const V &v):base_t(OP(o,v)){}
#if 0
 optree(enum op o,const std::string &id,const std::vector<optree> &vo={}):base_t(OP(o,id)){
   for( auto i:vo ){
     this->branches.push_back(static_cast<const base_t&>(i));
   }
 }
#endif
 optree(enum op o,const V &v,const std::vector<optree> &vo/*={}*/):base_t(OP(o,v)){
   for( auto i:vo ){
     this->branches.push_back(static_cast<const base_t&>(i));
   }
 }
 std::string stringify()const{
   return this->template recurse<struct OP::ps>(&OP::stringify);
  }
#if 0
 // V eval(const typename OP::symbol_table &syms={},const std::vector<V> &cols={})const{
 //   return base_t::template recurse<V,const typename OP::symbol_table &,const std::vector<V> &>(&OP::eval,syms,cols);
 //  }
#else
 // template<typename Vec=std::vector<V>,V1=std::vector<V>>
 // V eval(const typename OP::symbol_table &syms={},const V1 &cols={})const{
 //   return base_t::template recurse<V,const typename OP::symbol_table &,const Vec &>(&OP::eval,syms,cols);
 // }
 // template<typename V1=std::vector<V>>
 V eval(const typename OP::symbol_table &syms={},const V1 &cols={})const{
   // PHASE2 B1: populate constant_subtree (this node + every descendant)
   // before recurse() copies branches out for evaluation -- see
   // tree<C>::compute_constant_subtree() for why this ordering matters.
   this->compute_constant_subtree();
   return this->template recurse<V,const typename OP::symbol_table &,const V1 &>(&OP::eval,syms,cols);
 }
#endif
 ob_expr<V,V1> bind(const std::map<std::string,optree>&s){
   NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
   if( auto p=(this->o==qtl::op::name &&this->identifier?s.find(*this->identifier):s.end()); p!= s.end() ){
     return {p->second,true};
   }
   NOTRACE( std::cerr << *this << '\n'; )
   std::vector<base_t>v;
   bool b=false;
   for( auto const &x:this->branches ){
     NOTRACE( std::cerr << "x=" << x << '\n'; )
       NOTRACE( std::cerr << "(base_t)x=" << (base_t)x << '\n'; )
       NOTRACE( std::cerr << "base_t(x)" << base_t(x) << '\n'; )
       auto y=(optree((base_t)x,x.branches)).bind(s);
     NOTRACE( std::cerr << "y=" << y << '\n'; )
     b = (b||y);
     v.push_back(y);
   }
   if( !b ){ return {*this,b}; }
   //   return {{(base_t)*this,v},b};
      return {{*(base_t*)this,v},b};
 }
 //  operator base_t(){ return (base_t)*this; }
 // The expression to test against a RANGE of rows: every column-dependent
 // part that must not be judged over a range is replaced by unknown, so
 // admits() on the result returns F only if no row in the range can match.
 optree range_form()const{
   optree r(*this);
   to_range_form(r);
   return r;
 }
 private:
 static bool uses_column(const base_t &t){
   if( t.o==qtl::op::column ){ return true; }
   for( auto const &b:t.branches ){
     if( uses_column(b) ){ return true; }
   }
   return false;
 }
 static void to_range_form(base_t &t){
   if( !uses_column(t) ){ return; } // constant: evaluate as usual
   switch( qtl::capability(t.o) ){
   case qtl::range_capability::prunes:{
     bool plain=true; // every operand a column or a constant
     for( auto const &b:t.branches ){
       plain = plain && (b.o==qtl::op::column || !uses_column(b));
     }
     // a MATCH pattern must be a constant
     if( t.o==qtl::op::match && uses_column(t.branches[1]) ){ plain=false; }
     if( plain ){ return; }
   };break;
   case qtl::range_capability::transparent:{
     for( auto &b:t.branches ){ to_range_form(b); }
     return;
   };break;
   case qtl::range_capability::opaque:{};break;
   }
   t=base_t(OP(qtl::op::lit, V(qtl::kleen::U)));
 }
 public:
#define BASE_T std::map<int,std::set<typename V::b_t>>
 class hints:public BASE_T{
   using base_t=BASE_T;
   #undef BASE_T
   using base_t::base_t;
 }; // end class optree::hints
 hints hints()const{
   class hints ret;
   auto set=[&ret,this](sign s){
    using b_t=typename V::b_t;
     if( this->branches[0].o==qtl::op::column && this->branches[1].cachevalue ){
       auto i=std::stoul(*this->branches[0].identifier);
       if( s==sign(0) ){
	 ret[i].insert(this->branches[1].cachevalue->l());
	 ret[i].insert(this->branches[1].cachevalue->u());
       }else{
         ret[i].insert({this->branches[1].cachevalue->l().value(),s});
       }
     }else if(  this->branches[1].o==qtl::op::column && this->branches[0].cachevalue ){
       auto i=std::stoul(*this->branches[1].identifier);
       if( s==sign(0) ){
	 ret[i].insert(this->branches[0].cachevalue->l());
	 ret[i].insert(this->branches[0].cachevalue->u());
        }else{
         ret[i].insert({this->branches[0].cachevalue->l().value(),-s});
       }
     }
   };
   switch( this->o ){
   case qtl::op::equal_to: case qtl::op::not_equal_to: { set(sign(0)); }; break;
   case qtl::op::less: case qtl::op::greater_equal:{ set(sign(-1)); }; break;
   case qtl::op::greater: case qtl::op::less_equal:{ set(sign(1)); }; break;
   default: {
      if( qtl::capability(this->o)!=qtl::range_capability::transparent ){ break; }
      for( auto const &x:this->branches ){
	for( auto const &h:(optree((base_t)x,x.branches)).hints() ){
	  ret[h.first].insert(h.second.begin(),h.second.end());
        }
     }
   };break;
   }
   return ret;
 }
};//end class optree

// ob_expr class for optree - defined outside to avoid incomplete type
template<typename V=qtl::interval,typename V1=intvec<lex::scalar>>
class ob_expr:public optree<V,V1>{
   bool b=false;
   using base_t = optree<V,V1>;
 public:
    ob_expr(const optree<V,V1> &o,bool b=false):base_t(o),b(b){}
    operator optree<V,V1>()const{ return (optree<V,V1>)*this; }
    operator bool()const{ return this->b; }
}; // end class ob_expr

 using expr=optree<qtl::interval,intvec<lex::scalar>>;

template<typename V=qtl::interval,typename V1=std::vector<V>>
#define BASE_T std::optional<optree<V,V1>>
 class optexpr:public BASE_T{
   using base_t=BASE_T;
   #undef BASE_T
    public:
   using base_t::base_t;
   //    optexpr(const qtl::expr &e):base_t(std::optional<std::reference_wrapper<qtl::expr>>(std::ref(e))){}
   //   optexpr(const qtl::expr &e):base_t(e){
   //     (*(base_t*)this)=std::ref(e);
   //   }
   //   template<typename V/*=std::vector<qtl::interval>*/>
   kleen admits(const V1  &v)const{
     NOTRACE( std::cout << __PRETTY_FUNCTION__ << '(';
	    for( auto i:v ){ std::cout << i << ", "; }
	    std::cout << ')' << '\n'; )
       if( !(*this).has_value() ){ return kleen::T; }
     NOTRACE(
	     if( (*this).value().cachevalue.has_value() ){
	     std::cerr << (*this).value();
	   }
     )
       NOTRACE( std::cerr << (*this).value().stringify() << '=' << (*this).value().eval({},v) << '\n'; )
       return (*this).value().eval({},v);
   }  
   // see optree::range_form()
   optexpr range_form()const{
     if( !(*this).has_value() ){ return *this; }
     return optexpr((*this).value().range_form());
   }
 }; // end class optexpr
#if 1
// lit_expr: wrap a plain value as a literal expr leaf (op::lit + cachevalue),
// the same shape the parser produces for constants.
template<class L>
qtl::expr lit_expr(const L &l){ return qtl::expr(qtl::operation(qtl::op::lit, qtl::interval(l))); }
// Constraint for the value-operand comparison overloads below: plain values
// only — never expr/ob_expr (the exact overload handles those) and never
// bool (bind() and kleen logic mix bools with exprs; e.g. `b = (b||y)`).
template<class L>
inline constexpr bool is_expr_value_operand =
    !std::is_convertible_v<const L&, qtl::expr> && !std::is_same_v<std::decay_t<L>, bool>;
#define X(o,p) \
 qtl::expr operator o(const qtl::expr &l,const qtl::expr &r){	\
   return qtl::expr(qtl::op::p,{l,r}); \
 } \
 // end define
   X(*,multiplies)
   X(/,divides)
   X(+,plus)
   X(-,minus)
   X(&&,logical_and)
   X(||,logical_or)
#undef X
// Chained comparisons (F13, restored from upstream): applying a comparison to
// an expr that is itself a comparison — or a conjunction ending in one —
// rewrites into a conjunction sharing the middle operand, so in C++ source
// `lo < col < hi` builds lo<col && col<hi rather than less(less(lo,col),hi).
// (The SQL parser's `lo <= x::x < hi` interval syntax is separate: op::interval.)
#define X(O,p) \
qtl::expr operator O(const qtl::expr &l,const qtl::expr &r){ \
 switch( l.o ){ \
 case qtl::op::logical_and: \
   switch( l.branches[1].o ){ \
   case qtl::op::less: case qtl::op::less_equal: case qtl::op::not_equal_to: \
   case qtl::op::equal_to: case qtl::op::greater_equal: case qtl::op::greater: \
     return qtl::expr(qtl::op::logical_and, {l, operator O ( l.branches[1],r ) }); \
   default: \
     return qtl::expr(qtl::op::p,{l,r}); \
   } \
 case qtl::op::less: case qtl::op::less_equal: case qtl::op::not_equal_to: \
 case qtl::op::equal_to: case qtl::op::greater_equal: case qtl::op::greater: \
   return qtl::expr(qtl::op::logical_and,{l,qtl::expr(qtl::op::p,{l.branches[1],r})}); \
 default: \
   return qtl::expr(qtl::op::p,{l,r}); \
 } \
} \
template<class L, typename = std::enable_if_t<is_expr_value_operand<L>>> \
qtl::expr operator O(const L &l,const qtl::expr &r){ return operator O(lit_expr(l),r); } \
template<class R, typename = std::enable_if_t<is_expr_value_operand<R>>> \
qtl::expr operator O(const qtl::expr &l,const R &r){ return operator O(l,lit_expr(r)); } \
// end define
   X(<,less)
   X(<=,less_equal)
   X(!=,not_equal_to)
   X(==,equal_to)
   X(>=,greater_equal)
   X(>,greater)
#undef X
#endif
   //   double operator~(const operation<double>&x){
   //     return !x;
   //  }
   //  double operator|(const operation<double>&l,operation<double>&r){
   //    return (long)l | (long)r;
   //  }
 namespace literals{
     expr operator""_name(const char *c){
       return expr(qtl::op::name,std::string(c));
     }
     expr operator""_column(unsigned long long int i){
        std::stringstream s;
	s << i;
        return expr(qtl::op::column,s.str());
     }
   }
}
#if __INCLUDE_LEVEL__ + !defined __INCLUDE_LEVEL__ < 1+defined TEST_H
//using qtl::expr=optree<qtl::interval,intvec<lex::string>>;
qtl::expr e5(qtl::operation(qtl::op::lit,qtl::interval(5)));
qtl::expr e2(qtl::operation(qtl::op::lit,qtl::interval(2)));
qtl::expr e2p5(qtl::op::plus,{e5,e2});
qtl::expr e2t5(qtl::op::multiplies,{e5,e2});
qtl::expr e(qtl::op::minus,{e2t5,e2p5});
qtl::expr _e(qtl::op::negate,{{e}});
int main(){
#if 0
    std::cout << e.recurse<&qtl::operation<long>::eval>() << std::endl;
#elif 0
    //std::cout << e.recurse<&decltype(e)::eval>(0) << std::endl;
    //    std::cout << e.recurse<&qtl::operation<long>::eval>() << std::endl;
    std::cout << e.eval() << std::endl; 
    std::cout << e.recurse<&qtl::expr<long>::eval>() << std::endl;
    std::cout << e.recurse<&decltype(e)::eval>() << std::endl;
    //    std::cout << e.recurse<&(e.eval)>() << std::endl;
    std::cout << (long)e << std::endl;
    std::cout << e.re()  << std::endl;
#else
std::cout << e2.stringify() << std::endl;
exit(0);
std::cout << e.eval() << std::endl;
std::cout << e.stringify() << std::endl;
#endif

    //    std::cout << operator+(1,2) << std::endl;
          std::cout << std::operator+(std::string("a"),std::string("b")) << std::endl;

	  //          std::cout << std::operator+(1.2,2.3) << std::endl;
	  //	  std::cout << (1).std::operator+(2) << std::endl;
	  //          std::cout << std::string("a").operator+(std::string("a"),std::string("b")) << std::endl;

	  //	  std::cout << e.inorder(&decltype(e)::evalit ) << std::endl;
	  //	  std::cout << e.traverse(&decltype(e)::evalit ) << std::endl;

	  int x=1;
#ifdef __clang__
#define π M_PI // g++ error: macro names must be identifiers
#define π M_PI // g++ error: macro names must be identifiers
//#define  …  U342_200_246
#define º degree // g++ error: macro names must be identifiers  
	  //#define ⋯  uU+22EF
	    //	    int x…=0;  error: non-ASCII characters are not allowed outside of literals and identifiers

	  //	  int ∞=0; /*∞*/ // non-ASCII characters are not allowed outside of literals and identifiers
	    //	  int \U00e2889e=0; /*∞*/ // expected unqualified-id

	    //#define § section
	    //#define \U00e2889e xx  error: macro name must be an identifier
	    //	  int \U00e28baf/*⋯*/=0;
	    //	    int \u03C0 = 3;
#define ω omegaU+03C9 cf 89
#endif
#define \u03c9 ω omegaU+03C9 cf 89 // clang warning: 'ω' macro redefined 
#ifdef __clang__
#define ¨ U+00A8 DIAERESIS
#define ª U+00AA FEMININE ORDINAL INDICATOR
#define ¯ U+00AF MACRON
#define ˈ U+02C8 MODIFIER LETTER VERTICAL LINE
#define ᐞ U+141E CANADIAN SYLLABICS GLOTTAL STOP
#define ⁔ U+2054 INVERTED UNDERTIE
#define ₍ U+208D SUBSCRIPT LEFT PARENTHESIS
#define ₎ U+208E SUBSCRIPT RIGHT PARENTHESIS
#endif
#define \uFE5F ﹟                    ⟺
//#define ⟺	 U+27FA
//#define \u27FA LONG LEFT RIGHT DOUBLE ARROW
   //#define  ﹌   U+FE4C
#ifdef __clang__
  //	  /*
#define ð U+100B7 LINEAR B IDEOGRAM B176 TREE
	  //#define ð ð 
#define ð U+1F814 LEFTWARDS ARROW WITH EQUILATERAL ARROWHEAD  ð
//#define ð ðð
#endif
//#define \u2202 boundary
#define \u02da interor

	    //#define \u221E infinity
	    //#define \u29DE ⧞ INFINITY NEGATED WITH VERTICAL BAR
	    //#define \u29DD ⧝ TIE OVER INFINITY 
	    //#define \u267E ♾ PERMANENT PAPER SIGN
	    ///#define \u29DC ⧜ INCOMPLETE INFINITY
	    //#define \u00B1 ± PLUS-MINUS SIGN
	    //
	    //#define \u2213  minus-plus sign (∓) 
	    //#define ⋕ incomparable 
#define \u03B4 δ
#define \u1D5F ᵟ
	    //#define \u27e0  ⟠
#define \U0001d789 ð
#define \U0001d6db  ð
	    //#define \u2044 ⁄ Fraction slash
#define \u9650 é
//#define \u2300 null // error: macro name must be an identifier
//#define \u25CB ○ // error: macro name must be an identifier
//#define \u2193 ↓ // error: macro name must be an identifier
//#define \u22A5 ⊥ // error: macro name must be an identifier
//#define \u2349 ⍉ // error: macro name must be an identifier
//#define \u22A3 ⊣ // error: macro name must be an identifier
//#define \u22A2 ⊢ // error: macro name must be an identifier
}
#endif
