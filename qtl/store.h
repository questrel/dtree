#pragma once
//#define _LIBCPP_BEGIN_NAMESPACE_STD namespace std{
//#define _LIBCPP_END_NAMESPACE_STD }
#include "bounds.h"
#include "interval.h"
#include "out.h"
//#include <strstream>
#include "container.h"
#include "tree.h"
#include <cmath>
#include <functional>
//#include <optional>
#include <type_traits>
#include <typeinfo>
#include <unordered_set>
#include <cstddef>
#include <algorithm>
#include <variant>
#include "radix_map.h"
// Coroutines for C++20
#include <coroutine>
// using std::experimental::suspend_always=std::suspend_always;
#include "generator.h"
#include "dtree_shm.h" // a store in a mapped file
#include <sys/types.h>
#include <unistd.h>
#include "row.h"
#include "path.h"
#include "lattice.h"
#if 0
template<typename T>
  std::shared_ptr<T>::operator void*()const{
   return this->get();
  }
#endif
namespace qtl {
#define NOELIDECOLUMN
//class path;

// Phase2 C1: per-query traversal counters (ARCH §6/F10d observability).
// Same pattern as A1's warn_count (out.h) -- plain inline globals, always
// compiled, resettable from test code. Incremented at the four traversal
// sites in store::search_vertex / store::search_leaf (dedup_search calls
// search_vertex and adds no counted work of its own beyond what
// search_vertex/search_leaf already count). Printed under TRACE; read
// directly by test code (qtl::traversal_stats::...).
struct traversal_stats {
  // search_vertex() invoked (once per lattice vertex visited, leaf or interior).
  inline static unsigned long vertices_visited = 0;
  // interior vertex child pruned: re.admits(p2) == kleen::F before recursing.
  inline static unsigned long vertices_pruned = 0;
  // search_leaf() considered a row (called satisfies() on it).
  inline static unsigned long leaf_rows_evaluated = 0;
  // search_leaf() row satisfied the predicate and was co_yield-ed (before
  // dedup_search drops duplicates and rows outside the handle's prefix).
  inline static unsigned long rows_yielded = 0;
  static void reset(){
    vertices_visited = 0;
    vertices_pruned = 0;
    leaf_rows_evaluated = 0;
    rows_yielded = 0;
  }
  static void print(std::ostream &os = std::cerr){
    os << "traversal_stats{vertices_visited=" << vertices_visited
       << ", vertices_pruned=" << vertices_pruned
       << ", leaf_rows_evaluated=" << leaf_rows_evaluated
       << ", rows_yielded=" << rows_yielded << "}\n";
  }
};

class store {
  /*
      usage:
      store data;
      auto rows=data[expr];  
      for( auto row:rows ){
        std::cout << row << '\n';
      }
      data[{"col0"}]={"col1","col2","col3"};
      data[{"col0","col1","col2","col3"]=nulptr;
     */
  using boundary_t = qtl::boundary_t;
public:
  using splits     = qtl::splits;
  using facets     = qtl::facets;
  using vertex     = qtl::vertex;
  using vertex_ptr = qtl::vertex_ptr;
  class lattice;
  class trie;
  using segment    = qtl::segment;
  using path       = qtl::path;

  using expr    = path::expr;
  using optexpr = path::optexpr;


  // confluence: intended to track DAG-shared subtrees — paths that converge on the
  // same splits structure (consensus via ^=: keep if both sides agree, clear if they
  // differ). Currently only read in debug/TRACE output; never influences control flow.
  // The adaptive-splitting scheme that would use it is not yet complete.
  static inline std::map<path,std::optional<std::vector<splits>>,path::lexicographical_less> confluence;

#define BASE_T std::pair<path, qtl::counted_ptr<vertex>>
  class kv : public BASE_T , public std::enable_shared_from_this<kv> {
    using base_t = BASE_T;
#undef BASE_T
    using this_t = kv;

  public:
    using base_t::base_t;
    GET(path,0)
    GET(vertex,1)
    kv(const qtl::path &p)
      : base_t(p, root[p]){
      /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << p << ")" << '\n';)
     /**/NOTRACE(std::cerr << "this=" << this << '\n';)
     /**/NOTRACE(std::cerr << "path()=" << path() << '\n';)
     /**/NOTRACE(std::cerr << "vertex()=" << vertex() << '\n';)
    }
    //       #define BASE_T std::tuple<this_t *,facets::iterator>
    //       #define BASE_T std::tuple<std::shared_ptr<kv>,facets,facets::iterator>
    class iterator /*:public BASE_T*/
    {
      /* using base_t=BASE_T;*/
      /*#undef BASE_T*/
    public:
      //      kv* _r;
      std::shared_ptr<kv> _r;
      facets              _f;
      facets::iterator    _it;
      auto it()const{ return _it; }
      auto& it(){ return _it; }
      auto f(){
        return _f;
      }
      auto r()const{ return _r; }
      auto& r(){ return _r; }
      iterator(){
       /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
      }
    iterator(std::shared_ptr<kv> k)
        : _r(k)
        , _f(&(k->vertex()->divs()))
        , _it(_f.begin()){
	
       /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
       /**/NOTRACE(std::cerr << "this=" << this << '\n';)
       /**/NOTRACE(std::cerr << "k=" << k << " r()=" << r() << '\n';) ///
       /**/NOTRACE(std::cerr << "f=" << f() << '\n';)
       /**/NOTRACE(std::cerr << "it().d()=" << it().d() << '\n';)
       /**/NOTRACE(std::cerr << "it().it().base=" << it().it().base << '\n';)
       /**/NOTRACE(std::cerr << "r()=" << r() << '\n';)
       /**/NOTRACE(std::cerr << "r()->vertex()=" << r()->vertex() << '\n';)
      }
      auto operator*(){
        return *it();
      }
      auto operator++(){
	NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
        NOTRACE(std::cerr << it() << '\n';)
        ++it();
	NOTRACE(std::cerr << __FUNCTION__ << '=' << it() << '\n';)
	  //        if(it() == r()->vertex()->divs()[it().d()].end()){
	  // if(it() == it().end() ){
         /**/NOTRACE(std::cerr << "split()\n";)
	  //        }
        return *this;
      }
      auto operator=(nullptr_t n){
	NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
        it()=nullptr;
	return *this;
      }
      bool operator!=(const iterator &e)const{ return it()!=e.it(); }
      bool operator!=(nullptr_t n)const{
       /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
       /**/NOTRACE(std::cerr << "r()=" << /*(void*)*/ r() << '\n';)
       /**/NOTRACE(std::cerr << "r()->vertex():" << r()->vertex() << '\n';)
        assert(!r()->vertex()->is_leaf());
	NOTRACE(std::cerr << "return:" << (it() != n) << '\n';)
        return it() != n;
      }
      bool operator==(nullptr_t n)const{
        return !(*this != n);
      }
      auto end()const{ return nullptr; }
      // iterator operator=(const iterator &i){ return *this=i; } // infinite recursion
      inline auto& write(std::ostream &os=std::cout)const{
	os << "{" << it().d() << ":" << !it().it().first << ","<< it().it() << "," << !(it().it()!=nullptr)<<  "}";
	return os;
      }
    }; // end class kv::iterator
    friend std::ostream& operator<<(std::ostream &os, const iterator &o){
      o.write(os);
      return os;
    }
    auto begin(){
     /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
	NOTRACE( std::cerr << "vertex():" << vertex() << "\n"; )
	NOTRACE( std::cerr << "*vertex():" << *vertex() << "\n"; )
	//      NOTRACE( std::cerr << "*this:" ; this->write(); std::cerr << "\n"; )
      assert(!vertex()->is_leaf());
     /**/NOTRACE(std::cerr << "this=" << (void *)this << '\n';)
     /**/NOTRACE(std::cerr << "vertex().use_count()=" << vertex().use_count() << '\n';)
     /**/NOTRACE(std::cerr << "vertex().get()=" << (void *)vertex().get() << '\n';)

	auto ret = iterator( shared_from_this() );
     /**/NOTRACE(std::cerr << "this=ret.r()=" << /*(void*)*/ ret.r() << '\n';)
     /**/NOTRACE(std::cerr << "ret.r()->vertex().use_count()=" << ret.r()->vertex().use_count() << '\n';)
     /**/NOTRACE(std::cerr << "ret.r()->vertex().get()=" << (void *)ret.r()->vertex().get() << '\n';)
      return ret;
    }
    nullptr_t end(){
     /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
     /**/NOTRACE(std::cerr << "this=" << (void *)this << '\n';)
     /**/NOTRACE(std::cerr << "vertex().use_count()=" << vertex().use_count() << '\n';)
     /**/NOTRACE(std::cerr << "vertex().get()=" << (void *)vertex().get() << '\n';)
     /**/NOTRACE(std::cerr << "path()=" << path() << '\n';)
      assert(!vertex()->is_leaf());
      return nullptr; /*iterator(this,facets(vertex()->divs()).end());*/
    }
    auto this_p(){
      return this;
    }
    inline auto& write(std::ostream &os=std::cout )const{
	os << "{path="<<path()<<" *("<< vertex() << ")=" << *vertex() << "}"; 
	return os;
    }
    friend std::ostream& operator<<(std::ostream &os, const kv &o){
      o.write(os);
      return os;
    }
  }; // end class kv
  //     template<int i,typename T>
  //     inline auto getbase(T *t){ return std::get<i>(*(T::base_t*)t); }

#define BASE_T std::tuple<kv, int>
  class section : public BASE_T {
    using base_t = BASE_T;
#undef BASE_T
    using this_t = section;

  public:
    using base_t::base_t;
    auto kv(){
      return std::get<0>(*this);
    }
    auto i(){
      return std::get<1>(*this);
    }
#define BASE_T std::tuple<section *, facets::iterator>
    class iterator : public BASE_T {
      using base_t = BASE_T;
#undef BASE_T
    public:
      using base_t::base_t;
      auto v() const {
        return std::get<0>(*(base_t *)this);
      }
      auto &v(){
        return std::get<0>(*(base_t *)this);
      }
      auto it() const {
        return std::get<1>(*(base_t *)this);
      }
      auto &it(){
        return std::get<1>(*(base_t *)this);
      }
      auto operator*() const {
        return *it();
      }
      auto operator++(){
        /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
        return ++it();
      }
      auto operator!=(const iterator &i) const {
        return it() != i.it();
      }
      auto operator!=(nullptr_t n) const {
        return it() != v()->kv().end();
      }
      template<typename T>
      auto operator==(T t) const {
        return !(*this != t);
      }
    }; // end class section::iterator
  }; // end class section

  //#define BASE_T std::map<path, qtl::counted_ptr<vertex>,path::lexicographical_less,questrel::shared_memory_allocator<std::map<path,qtl::counted_ptr<vertex>>::value_type>>
// add a filter to a handle's predicate: both must hold
static inline void conjoin(path::optexpr &p, const qtl::expr &e){
  if( p.has_value() ){
    p = qtl::expr(qtl::op::logical_and, {p.value(), e});
  }else{
    p = e;
  }
}

#define BASE_T std::map<path, qtl::counted_ptr<vertex>, path::lexicographical_less>
  class lattice : public BASE_T {
    using base_t = BASE_T;
#undef BASE_T
  using lex_t=lex::vector<lex::tuple<path::lex_t,vertex::lex_t>>;
  std::optional<lex_t> buf;
  public:
    using base_t::base_t;
    using base_map=base_t;
    base_t *m;
#if 1
  lattice():lattice((std::string)__BASE_FILE__){}
  lattice(std::string file_name){
     NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << file_name << ")" << '\n';);
#if 0
    const char *map_file_name_c_str = (file_name + ".map").c_str();
    if (access(map_file_name_c_str, F_OK) == 0) { // file already exists
      questrel::shared_memory_allocator<base_t> a(map_file_name_c_str);
	m = a.get_root();
    } else { // file does not exist
      questrel::shared_memory_allocator<base_t> a(map_file_name_c_str);
	base_t *root = reinterpret_cast<base_t*>(a.allocate(sizeof(base_t)));
	a.set_root(root);
	m = new (root) base_t(a);
    }
    NOTRACE( std::cerr << "m=" << m << "\n"; )
	std::cerr << m->size() << ": " << m->max_size() << "\n"; 
    //    std::cerr << std::distance(m->begin(),m->end()) << "\n"; 
	for( auto x:*m ){
	     std::cerr << '{' << x.first << ", " << x.second  << "}" << '\n';
	}

    std::cerr << (*m)[{}] << "\n";
    (*m)[{}]= (*m)[{}];
	std::cerr << m->size() << ": " << m->max_size() << "\n"; 
	for( auto x:*m ){
	     std::cerr << '{' << x.first << ", " << x.second  << "}" << '\n';
	}
#endif
	m=&root;
  }
#endif

     base_t::mapped_type operator[](const path &p) const {
     /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << p << ")const" << '\n';);
      auto f = m->find(p); qtl::counted_ptr<vertex> v; if( f != m->end() ){ v = f->second; }
      if(!v){
        NOTRACE(std::cerr << "!v\n";);
        v = qtl::make_counted<vertex>();
        NOTRACE(std::cerr << (void *)v.get() << '\n';)
        NOTRACE(std::cerr << *v << '\n';)
        //	   base_t::operator[](p)=v;
        { questrel::in_segment in_file; (*m)[p] = v; }
        NOTRACE(std::cerr << (void *)base_t::operator[](p).get() << '\n';)
        NOTRACE(std::cerr << *base_t::operator[](p) << '\n';)
      }
      NOTRACE(std::cerr << (void *)v.get() << '\n';)
      NOTRACE(std::cerr << *v << '\n';)
      return v;
    }
#if 1
    base_t::mapped_type &operator[](const path &p){
     /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << p << ')' << '\n';);
      auto f = m->find(p); qtl::counted_ptr<vertex> v; if( f != m->end() ){ v = f->second; }
      if(!v){
        NOTRACE(std::cerr << "!v\n";);
        v = qtl::make_counted<vertex>();
       /**/NOTRACE(std::cerr << v << '\n';)
        //	   base_t::operator[](p)=v;
        { questrel::in_segment in_file; (*m)[p] = v; }
        NOTRACE(std::cerr << (void *)base_t::operator[](p).get() << '\n';)
        NOTRACE(std::cerr << *base_t::operator[](p) << '\n';)
      }
      NOTRACE(std::cerr << (void *)v.get() << '\n';)
      NOTRACE(std::cerr << *v << '\n';)
	return (*m)[p];
    }
#endif

#if 1
#  define BASE_T std::tuple<std::shared_ptr<kv>, path::requirements>
    class kve : public BASE_T {
      using base_t = BASE_T;
#  undef BASE_T
      using this_t = kve;

    public:
      using base_t::base_t;
      auto k() const {
       /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
       /**/NOTRACE(std::cerr << "this=" << this << '\n';)
        return *std::get<0>(*this);
      }
      auto &k(){
       /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
       /**/NOTRACE(std::cerr << "this=" << this << '\n';)
        return *std::get<0>(*this);
      }
      auto ksp()const{
	return std::get<0>(*this);
      }
      auto v() const {
        return k().vertex();
      }
      auto req() const {
        return std::get<1>(*this);
      }
      auto& req(){
        return std::get<1>(*this);
      }
      //         auto end(){ return kv().r()->end(); }
      kve(const path &p, const path::requirements &r)
        : base_t( std::make_shared<kv>(p), r){
	 
      }
      //         #define BASE_T std::tuple<const kve *,kv::iterator>
      class iterator /*:public BASE_T*/
      {
        /*     using base_t=BASE_T; */
        /* #undef BASE_T */
      public:
        //     using base_t::base_t;
        std::shared_ptr<kve> _r; 
	std::shared_ptr<kv>  _kv;
        kv::iterator         _it;
        kleen                e;
	std::vector<splits> links;
        auto it()const{ return _it; }
        auto& it(){ return _it; }
        auto r()const{ return _r; }
        auto& r(){ return _r; }
        //	   auto index(){ return it().it().index(); }
        auto path()const{
          return r()->k().path();
        }
        auto begin(){
         /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
         /**/NOTRACE(std::cerr << "this==" << this << '\n';)
         /**/NOTRACE(std::cerr << "r()=" << /*(void*)*/ r() << '\n';)
         /**/NOTRACE(std::cerr << "r()->k().this_p()=" << r()->k().this_p() << '\n';)
         /**/NOTRACE(std::cerr << "&_kv=" << &_kv << '\n';)
          auto ret = _kv->begin();
         /**/NOTRACE(std::cerr << "ret.r()=" << /*(void*)*/ ret.r() << '\n';)
         /**/NOTRACE(std::cerr << "ret.k()=" << /*(void*)*/ ret.r() << '\n';)
         /**/NOTRACE(std::cerr << "ret.r()->vertex().use_count()=" << ret.r()->vertex().use_count() << '\n';)
         /**/NOTRACE(std::cerr << "ret.r()->vertex().get()=" << (void *)ret.r()->vertex().get() << '\n';)
          return ret;
        }
        auto end(){
         /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
         /**/NOTRACE(std::cerr << "this=" << (void *)this << '\n';)
         /**/NOTRACE(std::cerr << "r()=" << /*(void*)*/ r() << '\n';)
         /**/NOTRACE(std::cerr << "it().r()=" << /*(void*)*/ it().r() << '\n';)
         /**/NOTRACE(std::cerr << "it().r()->vertex().get()=" << (void *)it().r()->vertex().get() << '\n';)
         /**/NOTRACE(std::cerr << "it().r()->vertex().use_count()=" << it().r()->vertex().use_count() << '\n';)
          return r()->k().end();
        }

        iterator(){
         /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
	    
        }
        iterator(std::shared_ptr<kve> r)
          : _r(r)
          , _kv( r->ksp() )
          , _it(_kv->begin()){
	  /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << r << ")" << '\n';)
         /**/NOTRACE(std::cerr << "r=" << r << '\n';)
	    /**/NOTRACE(std::cerr << "r->req()=" << r->req() << '\n';)
         /**/NOTRACE(std::cerr << "*this=" << *this << '\n';)
         /**/NOTRACE(std::cerr << "r()=" <<  this->r() << '\n';)
          //     /**/NOTRACE( std::cerr << "&r->k()=" << &r->k() << '\n'; ) // error: taking the address of a temporary object of type 'qtl::store::kv' [-Waddress-of-temporary]
         /**/NOTRACE(std::cerr << "*_kv=" << *_kv << '\n';)
         /**/NOTRACE(std::cerr << "it().r()=" << /* (void*)*/ it().r() << '\n';)
          assert(it().r());
         /**/NOTRACE(std::cerr << "*it().r()->vertex():" << *it().r()->vertex() << '\n';)
	    //	    NOTRACE( std::cerr <<  "_r" << _r << '\n'; )
	    //	    NOTRACE( std::cerr <<  "_r->req():" << _r->req() << '\n'; )
	 NOTRACE( std::cerr << "path():" << path() << "\n"; );

	  NOTRACE( std::cerr <<  "confluence[" << path() << "]=" << confluence[path()] << "\n"; )
{
  //TRACE( std::cerr << "confluence:" <<  confluence << '\n'; )
	    //  static std::map<std::string,std::string> mss;
	    //   TRACE( std::cerr << "std::map<std::string,std::string>:" <<  mss << '\n'; )
	    //  static std::map<int,int> mii;
	    //   TRACE( std::cerr <<  mii << '\n'; )
	    //     static std::map<std::vector<int>,std::vector<int>> mvivi;
	    //   TRACE( std::cerr <<  mvivi << '\n'; )
	    //   static  std::map<store::path,std::vector<splits>> mpvs;
	    //   TRACE( std::cerr << "std::map<path,std::vector<splits>>:" <<  mpvs << '\n'; )

     //     static  std::map<splits,store::path> msp;
     //   TRACE( std::cerr << "std::map<path,std::vector<splits>>:" <<  msp << '\n'; )

     //   static  std::map<store::path,splits> mps;
     //   TRACE( std::cerr << "std::map<path,splits>:" <<  mps << '\n'; )

     //     static  std::map<std::vector<splits>,splits> mvss;
     //   TRACE( std::cerr << "mvss:" <<  mvss << '\n'; )
 }
	  TRACE( std::cerr << "confluence:" <<  confluence << '\n'; )
	    satisfy();
	  // links= it().
        }
        //	   iterator(const kve &r):base_t(&r,r.k().begin()){
        //	    /**/NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
        //           }
        iterator(const qtl::path &p, const path::requirements &r)
          : iterator(std::make_shared<kve>(p, r)){
         /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << p << "," << r << ")" << '\n';)
         /**/NOTRACE(std::cerr << "this=" << this << '\n';)
         /**/NOTRACE(std::cerr << "r()=" << this->r() << '\n';)
	 /**/NOTRACE(std::cerr << "r()->req*(=" << this->r()->req() << '\n';)
        }
#  if 0
	   auto operator=(const iterator&i){
	    /**/NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
                *(base_t*)this=i;
                std::get<0>(*(base_t*)this)=std::get<0>(i);
                std::get<1>(*(base_t*)this)=std::get<1>(i);
	   }
#  endif
         void satisfy(){
         TRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	  NOTRACE( std::cerr <<  "r()" << r() << '\n'; )
	 NOTRACE( std::cerr << "r()->req():" << r()->req() << '\n'; )
	   TRACE( std::cerr << "path():" << path() << '\n'; )
	   while( it()!=it().end() && (path() + *it()).satisfies(r()->req()) == kleen::F ){
	     TRACE( std::cerr << "skip " << *it() << '\n'; )
	     ++it();
           }
	   NOTRACE( if( it()!=it().end() ){ std::cerr << "satisfied:" << *it() << "\n"; } )
	   NOTRACE( if( it()==it().end() ){ std::cerr << "satisfy:end()" << "\n"; } )
	 }
         auto operator++(){
         /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
	  ++it();
	  satisfy();
	  if( it() != it().end() ){
           /**/NOTRACE(std::cerr << "split()\n";)
          }
	NOTRACE(std::cerr << __FUNCTION__ << '=' << *this << '\n';)
          return *this;

        }
          auto operator*(){
          return *it();
        }
	bool operator!=(const iterator &e)const{ return it()!=e.it(); }
        template<typename E>
        bool operator!=(E e)const{
         /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
         /**/NOTRACE(std::cerr << "this=" << (void *)this << '\n';)
         /**/NOTRACE(std::cerr << "r()=" << /*(void*)*/ r() << '\n';)
         /**/NOTRACE(std::cerr << "r()->v().use_count()=" << r()->v().use_count() << '\n';)
         /**/NOTRACE(std::cerr << "r()->v().get()=" << (void *)r()->v().get() << '\n';)
         /**/NOTRACE(std::cerr << "it().r()=" << /*(void*)*/ it().r() << '\n';)
          assert(it().r());
         /**/NOTRACE(std::cerr << "it().r()->vertex().get()=" << (void *)it().r()->vertex().get() << '\n';)
         /**/NOTRACE(std::cerr << "it().r()->vertex().use_count()=" << it().r()->vertex().use_count() << '\n';)
         /**/NOTRACE(std::cerr << "it().r()->path()=" << it().r()->path() << '\n';)
          return it() != e;
        }
        template<class E>
        bool operator==(const E &e)const{
          return !(*this != e);
        }
        iterator(const iterator &) = default;
        iterator &operator=(const iterator &other) = default; // lldb error: call to implicitly-deleted copy constructor of 'qtl::store::lattice::kve::iterator'
        //copy constructor of 'iterator' is implicitly deleted because field '_it' has a deleted copy constructor
        //copy constructor of 'iterator' is implicitly deleted because base class 'std::__1::tuple<int, qtl::store::splits::iterator>' has a deleted copy constructor
        //copy constructor is implicitly deleted because 'tuple<int, qtl::store::splits::iterator>' has a user-declared move assignment operator
     	inline std::ostream &write(std::ostream &os=std::cout )const{
	  os << "{"<< path()<< ",";
	  if( it()==_r->k().end() ){
  	    os << "end()";
 	  }else{
	    os << *it();
	  }
	  os << "}";
	  return os;
        }
      }; // end class kve::iterator
      friend std::ostream &operator<<(std::ostream &os, const iterator &o){
	o.write(os);
        return os;
     }

#  if 1
      iterator begin(){
       /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
       /**/NOTRACE(std::cerr << "this=" << (void *)this << '\n';)
       /**/NOTRACE(std::cerr << "v().use_count()=" << v().use_count() << '\n';)
       /**/NOTRACE(std::cerr << "v().get()=" << (void *)v().get() << '\n';)
        //	     auto it=iterator(this); ///
        iterator it(std::shared_ptr<kve>(this));
       /**/NOTRACE(std::cerr << "&it=" << (void *)&it << '\n';)
       /**/NOTRACE(std::cerr << "it.r()=" << /*(void*)*/ it.r() << '\n';)
       /**/NOTRACE(std::cerr << "it.it().r()=" << /*(void*)*/ it.it().r() << '\n';)
       /**/NOTRACE(assert(it.it().r());)
       /**/NOTRACE(std::cerr << "it.it().r()->vertex().get()=" << (void *)it.it().r()->vertex().get() << '\n';)
       /**/NOTRACE(std::cerr << "it.it().r()->vertex().use_count()=" << it.it().r()->vertex().use_count() << '\n';)

        if(it != it.end() && (path() + *it).satisfies(req()) == kleen::F){
          ++it;
        }
        return it;
      }
#  endif
      std::ostream & write(std::ostream &os)const{
	os << "{/*k:*/" << k() << ", req:" << req() << "}";
        return os;
      }
      friend std::ostream &operator<<(std::ostream &os, const kve &o){
	o.write(os);
        return os;
     }      
    }; // end class kve
#endif
//#if 1
#define BASE_T std::vector<kve::iterator>
    class stack : public BASE_T {
      using base_t = BASE_T;
#undef BASE_T
    public:
      using base_t::base_t;
      qtl::counted_ptr<vertex> l;
      mutable path::requirements      predicate;
      class leaf {
      public:
        using iterator = range<rows>;
      };
      class branch {
      public:
        using iterator = kve::iterator;
      };
      leaf::iterator   li;
      //    mutable branch::iterator bi;
      mutable path p;
      //	 auto index(){ return base_t::back().index(); }
      auto it()const{ 
	if( empty() ){
             NOTRACE( std::cerr << __PRETTY_FUNCTION__ << " empty()\n"; )
              return branch::iterator();
        }
        return back();
      }
      auto& it(){
	if( empty() ){
             NOTRACE( std::cerr << __PRETTY_FUNCTION__ << " empty()\n"; )
        }
	return back();
      }
      #if 0
      auto path()const{
	if( empty() ){ return p;}
        p=back().path();
	return back().path();
      }
      #endif
      auto path()const{
	return p;
      }
      auto& path(){
	return p;
      }
      auto path(const qtl::path &p){
	path()=p;
	l=root[path()];
	return l;
      }
      auto req0()const{
	return predicate;
      }
      auto req()const{
	if( empty() ){
	  NOTRACE( std::cerr << __PRETTY_FUNCTION__ << " empty()\n"; )
            return predicate;
        }else{
	  //predicate=it().r()->req();
          return it().r()->req();
	}
      }
      auto& req(){
	if( empty() ){
	  NOTRACE( std::cerr << __PRETTY_FUNCTION__ << " empty()\n"; )
            return predicate;
        }else{
	  //predicate=it().r()->req();
          return it().r()->req();
	}
      }
      bool is_leaf() const {
        return l->is_leaf();
      }
      auto leaf_it() const {
        assert(is_leaf());
        return li;
      }
      auto &leaf_it(){
        assert(is_leaf()); 
        return li;
      }
      bool push_back(const branch::iterator &b, bool e = false){
         TRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << b << ", " << e << ") !" << empty() << "&&" << is_leaf() << '\n';)
	 TRACE( std::cerr << *this << "\n"; )
	   if( empty() ){
	     l=root[{}];
	     if( !is_leaf() ){
	       if(  b.it() != b.it().end() ){
		 NOTRACE( std::cerr << "root=" << root << '\n'; )
               }
	       assert( b.it() != b.it().end() );
	       base_t::push_back(b);
	       assert( b.it() != b.it().end() );
   	       NOTRACE( std::cerr << path() << " <- " << path() << "+" << *b.it() << '='; )
	       path() += *b.it();
	       l=root[path()];
	       NOTRACE( std::cerr << *this << '\n'; )
	       return true;
             }
	   }
           if( is_leaf() ){
	    NOTRACE( std::cerr << "leaf()\n"; )
	    leaf_it() = &(l->log());
            return false;
           }
	   NOTRACE( if( !empty() ){ std::cerr << "it():" << it() << "\n"; } ) //7404

   	  base_t::push_back( kve::iterator(p, req()) );

	   NOTRACE( std::cerr << "*this:" << *this << '\n'; )
	   NOTRACE( std::cerr << "b:"  << b << '\n'; )
	   NOTRACE(  std::cerr << b.it() << '\n'; ) 
	   assert( b.it() != b.it().end() );
	 NOTRACE( std::cerr << path() << " <- " << path() << "+" << *b.it() << '='; ) //7434
	   auto p=path()+*b.it();
	  NOTRACE( std::cerr << p << "\n"; )

	  NOTRACE( std::cerr << "l:" << l << " <- "; )
	    path(p);
	NOTRACE( std::cerr << l << "\n"; )

	assert(root[path()]==l);

        if(is_leaf()){
	  NOTRACE( if( is_leaf() ){ std::cerr << "li.r():" << li.r() << "\n";  } )
          leaf_it() = &(l->log());
	  TRACE( std::cerr << "leaf_it():"  << leaf_it() << "\n"; )
	  TRACE(std::cerr << "stack():" << *this << '\n'; )
          return false;
        } else {
          req()  = e ? path::requirements(req().prefix()) : req();
          NOTRACE( std::cerr << __LINE__ << " req(): " << req() << '\n'; );
  	//NOTRACE( std::cerr << __LINE__ << *this << '\n'; )
	  NOTRACE( std::cerr << "branch_it():"  << it() << "\n"; )
	  TRACE(std::cerr << "stack():" << *this << '\n'; )
          return true;
        }
      }
      leaf::iterator push_to_leaf(){	
	TRACE(std::cerr << __PRETTY_FUNCTION__ <<  '\n';)
	  //assert(root[path()]==l);
	while( !is_leaf() ){ 
	  if( it()==it().end() ){
	      NOTRACE( std::cerr << *this << "end()\n"; );
	      return nullptr;
	  }
	  NOTRACE(std::cerr << __LINE__ <<  '\n';)
  	  NOTRACE( std::cerr << *this << '\n'; )
  	  NOTRACE( std::cerr << l << '\n'; )
  	  NOTRACE( std::cerr << *l << '\n'; )
  	  NOTRACE( std::cerr << "it():" << it() << '\n'; )
  	  NOTRACE( std::cerr << "it().it()" << it().it() << '\n'; )
  	  NOTRACE( std::cerr << "it().it().it():" << it().it().it() << '\n'; )
  	  assert( it() != it().end() );
  	  NOTRACE( std::cerr << "*it()" << *it() << '\n'; )
          auto p=path() + *it();
  	  NOTRACE( std::cerr << p << '=' <<path() << "+" << *it() << '\n'; )
	  if( auto e=(p).satisfies(req()); e !=  kleen::F ){
	     NOTRACE(std::cerr << __LINE__ <<  '\n';)
	      l=root[p];
	      NOTRACE( std::cerr << "*l:" << l << '\n' << *l << "\n"; )
	      if( !is_leaf() ){
      	        base_t::push_back(/*bi = */kve::iterator(p, e==kleen::T?path::requirements(req().prefix()) : req()));
              }
              path()=p;
  	      //assert(root[path()]==l);
  	      //assert( it() != it().end() ); // fail
	  }else if( it()!=it().end() ){
	    NOTRACE( std::cerr << "skip it():" << *it() << '\n'; );
	      ++it();
  	      //assert(root[path()]==l);
	    NOTRACE( std::cerr << "++it():" << *it() << '\n'; );
	    NOTRACE(std::cerr << __LINE__ <<  '\n';)
	   }else{
	    NOTRACE( std::cerr << __LINE__ << *this << "end()\n"; );
	      return nullptr;
          }
	}
	assert(root[path()]==l);
	leaf_it()=&(l->log());
	NOTRACE( std::cerr << "leaf_it():"  << leaf_it() << "\n"; )
        NOTRACE(std::cerr << "stack():" << *this << '\n'; )
	return leaf_it();
      }
      bool pop_back(){
	TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
        if( empty() ){
	  NOTRACE(std::cerr << "assert failed !stack().empty()" << '\n';)
	  path()={};
          return false;
        }
	NOTRACE(std::cerr << *this << '\n'; )
	NOTRACE( std::cerr << "it:{" << it()  << " <- "; ) 
        base_t::pop_back();
        if( empty() ){
	  path({});
	  NOTRACE( std::cerr << "empty()}\n"; ) 
          return false;
        }
	NOTRACE( std::cerr << it() << "}\n"; );
	  NOTRACE( std::cerr << "it().it().r():" << it().it().r()  << "\n"; )	  
	  NOTRACE( std::cerr << "it().it().r()->vertex():" << it().it().r()->vertex()  << "\n"; )	  
	  NOTRACE( std::cerr << "*it().it().r()->vertex():" << *it().it().r()->vertex()  << "\n"; ) 

	  NOTRACE( std::cerr << "l:{" << l  << " <- "; ) 
        l         = it().r()->v();
	  TRACE( std::cerr << l  << "}" << '\n'; ) 

	  NOTRACE( std::cerr << "*it().it().r()->vertex():" << *it().it().r()->vertex()  << "\n"; ) 
	  NOTRACE( std::cerr << "path():" << path() << "\n"; )
       return true;
      }
      std::optional<leaf::iterator> operator++(){
	  TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	if( empty() ){ return {}; }

	while( it() == it().end() /*|| is_leaf()*/ ){
	  NOTRACE(std::cerr << "it():" << it() << " is_leaf():" << is_leaf() << '\n'; )
	  NOTRACE( std::cerr << "it().it():"  << it().it() << '\n');
  	  NOTRACE( if( it() == it().end() ){ std::cerr << "end()\n"; }else{ std::cerr << *it() << '\n'; } )
          pop_back();
	  NOTRACE( if( !empty() ){ std::cerr << "it():"  << it() << '\n'; }else{  std::cerr << "it(): empty()" << "\n"; } )
	  NOTRACE( if( empty() || it() == it().end() ){ std::cerr << "end()\n"; }else{ std::cerr << *it() << '\n'; } )
	  if( empty() ){ return {}; }

       }
       NOTRACE( std::cerr << "is_leaf():" << is_leaf() << '\n'; );
       NOTRACE( std::cerr << "*l:" << *l << '\n'; );
       NOTRACE( std::cerr << "it()!=it().end() : " <<  std::boolalpha << (it() != it().end())  << '\n'; )
       if( empty() || it()==it().end() ){ 
	   NOTRACE( std::cerr << "end(" << size() << ")\n"; ); 
	   return {};
       }else{
	   NOTRACE( std::cerr << *it() << ")\n"; ); 
       }
       NOTRACE( std::cerr << "path():" << path() <<  "\n"; )
	 
       TRACE( std::cerr << "it():" << it() << '\n'; ) 
       TRACE( std::cerr << "it()!=it().end() : " <<  std::boolalpha << (it() != it().end())  << '\n'; )
       ++it();
       TRACE( std::cerr << "++it():" << it() << '\n'; )
       TRACE( std::cerr << "it()!=it().end() : " <<  std::boolalpha << (it() != it().end())  << '\n'; )

       if( it()==it().end() ){
	 return operator++();
       }
       //push_back(*it());
       TRACE( std::cerr << "path():" << path() <<  " <- "; )
       path() = it().path() + *it();
       TRACE( std::cerr << path() << "=" << it().path() << " + " << *it() << "\n"; )
       l      = root[path()];
      
       push_to_leaf();
      
       if( it()!=it().end() ){
	 return leaf_it();
       }
       return operator++();
      }
      inline auto& write(std::ostream &os=std::cout )const{

	os << "path=" << path() << '\n';
        TRACE( os << "ptr<vertex>:" << l << '\n'; )
	if( l ){ os << "*vertex=" << *l << '\n'; }
	if( is_leaf() ){
	  os << "leaf::iterator=" << leaf_it() << '\n';
        }else if( stack().size() ){
	  os << "branch::iterator=" << it() << '\n';
        }
	os << "stack: size()=" << size() ;
        if( size() > 1 ){ os << ": {\n"; }
	for( auto x:*(base_t*)this ){
	  os << /*x.path() << ":" <<*/ x << "\n";
        }
        if( size()>1 ){ os << "}//stack"; }
	os << "\n";
	return os;
      }
      friend std::ostream& operator<<(std::ostream &os, const stack &o){
	o.write(os);
        return os;
     }

    }; // end class stack

#define BASE_T std::tuple<stack,  range<rows>>
    class iterator : public BASE_T {
      using base_t = BASE_T;
#undef BASE_T
    public:
      using base_t::base_t;
      // Adaptive trie restructuring (database cracking):
      // pass/fail accumulate O(log²(n)) samples of rows seen by this query.
      // On each leaf exhaustion, split() inspects these samples to find a
      // boundary that separates pass from fail rows, then calls split(ki,i,b)
      // to add a new trie node — improving future queries on the same data.
      // The split optimisation is not yet complete; split() currently only
      // collects candidates without committing (see choosesplit / partcount).
      mutable sample<row>pass;
      mutable sample<row> fail;
      //qtl::tree::optree::hints mutable hints;
      auto stack() const {
        return std::get<0>(*this);
      };
      auto &stack(){
        NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
        return std::get<0>(*this);
      };
      auto v() const {
        return stack().l;
      };
      auto it() const { // leaf iterator
        return std::get<1>(*this);
      };
      auto &it(){
        NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
        return std::get<1>(*this);
      };
      auto req() const {
        return stack().req();
      }
      auto path()const{
        return stack().path();
      }
      /*std::vector<lex::string>*/ auto operator*(){
       NOTRACE(std::cerr << __PRETTY_FUNCTION__ << stack().predicate << '\n';)

	  assert( it()!=it().end() );

	auto ret=(*it()) + path();
       	while( ret.size() && ret.back()== nullptr/* "\0xff\0xff\0xff"*/ ){ ret.pop_back(); }
        return ret;
      }

      //    iterator(nullptr_t p){}

    iterator(const path::requirements &r, bool lval=false) :  base_t({}, {}){
	/**/TRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << r << ")" << '\n';)
       /**/NOTRACE(std::cerr << (void *)root[{}].get() << '\n';)
        //auto p=root[{}];
	  //TRACE(std::cerr << "p.get()=" << (void *)p.get() << '\n';)
	  stack().path({});
	  NOTRACE( std::cerr << "stack().path()" << stack().path() << "\n"; )
	  NOTRACE( std::cerr << "*root[" << path() << "]:" << *root[path()] << "\n"; )
	  NOTRACE( std::cerr << "*stack().l" << *stack().l << "\n"; )
        //stack().l         = root[stack().path()];
	    stack().req() = r;  // 7290
        stack().predicate = r;
	//TRACE( std::cerr << "stack().req():" << stack().req() << "\n"; );
       /**/NOTRACE(std::cerr << stack().l << '\n');
        //TRACE(std::cerr << "p.get()=" << (void *)p.get() << '\n';)
	/**/NOTRACE(std::cerr << stack().l << " -> " << *(stack().l) << '\n');
        assert(stack().l);

        while(!stack().is_leaf()){
          NOTRACE( std::cerr << __LINE__ << " r:" <<r );
	  NOTRACE( std::cerr << "*root[" << path() << "]:" << *root[path()] << "\n"; ) // 7291. 7359
	  NOTRACE( std::cerr << "stack().path()" << stack().path() << "\n"; )
	  NOTRACE( std::cerr << "*stack().l" << *stack().l << "\n"; )
          NOTRACE( std::cerr << kve::iterator(path(), r) << '\n'; )
	    stack().push_back(kve::iterator(stack().path(), r)); // 7393
        }

       /**/NOTRACE(std::cerr << (void *)&(stack().l->log()) << '\n';)
       NOTRACE(std::cerr << (stack().l->log()) << '\n';)
        it() = &(stack().l->log());
	NOTRACE( std::cerr << "stack().req():" << stack().req() << "\n"; );
	if( !lval ){
	  while( !stack().empty() && it()==it().end() ){
	     NOTRACE( std::cerr << __LINE__ << " end()" << '\n'; )
	     it()=(++stack()).value_or(nullptr);
	  }
	  TRACE(
             if( it()!=it().end() ){
	       std::cerr << "(" << path() << " + " << *it() << " = " << (path() + *it()) << ").satisfies(" << stack().req() << ")" << '\n';
             }
           )
	  if(it() != it().end() && (path() , *it()).satisfies(stack().req0()) != kleen::T){
	    fail.push_back(*it());
	    TRACE( std::cerr << "fail(" << *it() << ")\n"; )
            ++*this;
          }{
	    if( it() != it().end() ){
	      TRACE( std::cerr << "else pass(" << *it() << ")\n"; );
	      pass.push_back(*it());
	    }{
	      TRACE( std::cerr << "else end(" << ")\n"; );
	    }
	  }
	}else{
	  TRACE( std::cerr << "elsif( lval )" << "\n"; )
        }
       /**/NOTRACE( std::cerr << "it().r():" << (void *)it().r() << '\n';)
    }
    iterator operator++(){
        NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
        while(1){
	  NOTRACE( std::cerr << "it():" << it() << "\n"; )
	  assert( it()!=it().end() );
	  ++it();
	  NOTRACE( std::cerr << "++it():" << it() << "\n"; ) // ++it():{0x606000003638,end()}
          NOTRACE( std::cerr << "it() == it().end():" << (it() == it().end()) << '\n'; )
	while( it()==it().end() ){
	  TRACE( std::cerr << "stack().size() : " << stack().size() << '\n'; )
	    split(*this); //
	  pass.clear(); fail.clear();
	  NOTRACE( std::cerr << "stack().size() : " << stack().size() << '\n'; )
	    if( stack().empty() ){
              return *this;
	    }
	  it()=(++stack()).value_or(nullptr);
	  NOTRACE( std::cerr << it().r() << "->begin()" << &it().r()->begin()[0]<< "->end()" << &it().r()->end()[0] << ",end()-it()=" << it().end()-it().it() << "\n"; )

	  NOTRACE( std::cerr << "stack().size() : " << stack().size() << '\n'; )  // leaf_it():{0x6060000036f8,end()} // stack().size() : 1
	    if( stack().empty() ){
	      it()=nullptr;
              return *this;
	    }
        }
	assert( it()!=it().end() ); 
	TRACE( std::cerr << it() << '\n'; )
	if( (path() , *it()).satisfies(stack().req0()) != kleen::T){
          fail.push_back(*it());
	  TRACE( std::cerr<<"fail(" << *it() << ")\n"; )
	    //   return ++*this;  // // //
        } else {
	  TRACE( std::cerr<<"pass(" << *it() << ")\n"; )
          pass.push_back(*it());
          return *this;
        }
	}
      }
      bool operator!=(nullptr_t n){
	NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
        NOTRACE( std::cerr << stack().size() << ":"<< it().end()-it().it() << '\n'; )
        return !stack().empty() || it() != it().end();
      }
      auto end()const{ return nullptr; }
      inline auto &write(std::ostream &os=std::cout)const{
	if( it() == it().end() ){
	  os << "end()";
	}else{
	  os << *it();
	}
	return os;
      }
      friend std::ostream &operator<<(std::ostream &os, const iterator &o){
        o.write(os);
        return os;
      }
    }; // end class lattice::iterator;
    //#endif

    operator lex_t()const{
      TRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
      lex_t ret;
      std::vector<lex::tuple<path::lex_t,vertex::lex_t>>r;
      //      for( auto x:*this ){
      for( auto x:*m ){
	path::lex_t p=x.first;
	vertex::lex_t v=*x.second;;
	TRACE( std::cerr << "[" << p << "]" NOTRACE( << " = " << v ) << "\n"; );
	lex::tuple<path::lex_t,vertex::lex_t>l{p,v};
        NOTRACE( std::cerr << "l:" << l << '\n'; )
	TRACE( std::cerr << l.size() << "\n"; )
	r.push_back(l);
      }
      ret=r;
      return ret;
    }
  lattice(const base_t& b):base_t(b){  }
  lattice(const lex_t& t){
      NOTRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << t << ")" << '\n'; )
      std::vector<lex::tuple<path::lex_t,vertex::lex_t>>v;
      base_t b;
      //      lex::vector<lex::string>lvls=t;
      std::vector<lex::tuple<path::lex_t,vertex::lex_t>>svls=t;
      //      v=t; 
      for( auto x:svls ){
        NOTRACE( std::cerr << "x=(" << qtl::type_name<decltype(x)>() << ")" << x << '\n'; )
	  lex::tuple<path::lex_t,vertex::lex_t> lt=x;
          NOTRACE( std::cerr << "lt=" << lt << '\n'; )
	  std::tuple<path::lex_t,vertex::lex_t> st=lt; 
          NOTRACE( std::cerr << "std::get<0>(st)._this.__size" << std::get<0>(st)._this.size() << '\n'; )
          NOTRACE( std::cerr << "st=" << "{" << std::get<0>(st) << "," << std::get<1>(st) << "}" << '\n'; )
          auto [lp,lv]=st;
	  NOTRACE( std::cerr << "[(" << qtl::type_name<decltype(lp)>() << ")" << lp << ",(" << qtl::type_name<decltype(lv)>() << ")" << lv << "]\n"; )
	  path p=lp;
	  if( lv._this.data()[0]=='f' ){
	    auto a=1;
	  }
	  vertex v=lv;
          NOTRACE( std::cerr << "{p,v}:" << "{" << p << "," << v << "}" << '\n'; )
	  auto sv=qtl::make_counted<vertex>(v);
	  b[p]=sv;
      }   
      //      NOTRACE( std::cerr << r << '\n'; )
      *this=b;
    }
    inline std::ostream &write(std::ostream &os=std::cout, int indent = 0)const{
      os << *(base_t *)this;
      return os;
    }
     void save(const std::string &f="store.dat"){
       //TRACE(
       std::cerr << __PRETTY_FUNCTION__ << "(" << f << ")" << '\n';
       //)
     std::ofstream o(f, std::ios::binary);
     NOTRACE( std::cerr << "*this="<< *this << '\n'; )
     NOTRACE( std::cerr << "*m=" << *m << '\n'; )
       auto l=(lex_t)*this;
       //       auto l=(lex_t)*m;
     NOTRACE( std::cerr << "l=" << l << '\n'; )
       auto s=lex::string::_string(l); // the encoded bytes: converting would decode them
     NOTRACE( std::cerr << "s=" << qtl::visible(s) << '\n'; )
       //       auto v=(std::string_view)l;
       //     NOTRACE( std::cerr << "v=" << qtl::visible(v) << '\n'; )
     o.write(s.data(),s.size());
    }
    void get(const std::string &f="store.dat"){
      //NOTRACE(
      std::cerr << __PRETTY_FUNCTION__ << "(" << f << ")" << '\n';
      //)
       std::ifstream i(f, std::ios::binary | std::ios::ate);
     //     std::streambuf sb;
     //     std::stringbuf sb;
     //     std::basic_streambuf<char> sb;
     // i>>sb;
     i.seekg(0,std::ios_base::end);
     //i.seekg(0,std::istringstream::end);
     auto size=i.tellg();
     std::cerr << "size=" << size << "\n";
     if( size<=0 ){
       *(base_t*)this=lattice();
       //std::cerr << __LINE__ << '\n';
       return;
     }
     std::string s1(size,'\0');
     i.seekg(0,std::ios_base::beg);
     //i.seekg(0,std::istrstream::beg);

     //      std::cerr << __LINE__ << '\n';
     i.read(s1.data(),size);
     NOTRACE( std::cerr << "s1:" << qtl::visible(s1) <<  '\n';  )
       //      std::cerr << __LINE__ << '\n';
     auto r=(lex::raw)s1;
     //      std::cerr << __LINE__ << '\n';
     NOTRACE( std::cerr << "r:" << qtl::visible(r) <<  '\n';  )
       buf=(lex_t)r;
     //*(base_t*)this=lattice(*buf);
     //      std::cerr << __LINE__ << '\n';
       *(base_t*)m=lattice(*buf);
       // std::cerr << __LINE__ << '\n';
       NOTRACE( std::cerr << *this << '\n'; )
	 if( NOTRACE(1+)0 ){
	   std::string b=(std::string)*buf;
	   std::string s2=(std::string)(lex_t)*this;
           if( s2!=b ){
	     std::cerr << "*this" << *this << '\n';
             std::cerr << "buf:" << qtl::visible((std::string)*buf) <<  '\n'; 
	     std::cerr << "s2:" << qtl::visible(s2) << '\n';
           }
	   assert(s2==(std::string)*buf);
	 }
    }

  }; // end class lattice;
  friend std::ostream &operator<<(std::ostream &os, const lattice &o){
    for( auto x:*(o.m) ){
      os << "{" << x.first << " -> " << x.second << "},\n";
    }
    return os;
  }

  static inline lattice root;

  static inline std::shared_ptr<class lattice> rp = std::make_shared<class lattice>(root);

  friend std::ostream &operator<<(std::ostream &os, const store &o){
    //    o.rp.get()->write(os);
    root.write(os);
    return os;
  }
  void clear(){
    root.clear();
  }

#if 1
  static std::optional<boundary_t> partcount0(int i, const sample<row> &p, const sample<row> &f, const std::set<boundary_t> &B){
    TRACE( std::cerr << __PRETTY_FUNCTION__ << "(\n" << i << ","  << p << ",\n" << f << "," << B << ")" << '\n'; )

    if( p.empty()||f.empty() ){ return {}; }
    std::optional<boundary_t> ret;
    int                       p0 = -1, p1;
    int                       f0, f1;
    boundary_t b0;
    // want all pass on one side, at least one failure on the other sidr
    for(auto b : B){
      auto lt = [b, i](const row &r){ return r.size()<=i || r[i] < b; };
      p1      = std::count_if(p.begin(), p.end(), lt);
      f1      = std::count_if(f.begin(), f.end(), lt);
      if( p1==0 && f1>0 ){  // some fail | all pass
        TRACE(std::cerr << p1 << "," << f1 << "," << b << '\n'; )
	b0=b; // possible higher bound
        p0=p1;
        f0=f1;
      }
      if( p0 == 0 && p1 > 0 ){
	ret = b0; // highest possible low bound
        TRACE(std::cerr << p0 << "," << p1 << "," << f1 << "," << b << '\n';)
        p0=p1;
      }
      if( p1 == p.size() && f1 < f.size() ){ // all pass | some fail
        TRACE(std::cerr << p1 << "," << f1 << "," << b << '\n';)
        if( p0<=0 || f0 < f.size() - f1 ){ // if no low bound or high bound isolates more failures
          ret = b;  // lowest possible high bound
        }
        break;
      }
    }
    TRACE( if( ret ){ std::cerr << *ret << '\n'; } )
    return ret;
  }
  static std::tuple<int,boundary_t> partcount(int i, const sample<row> &p, const sample<row> &f, const std::set<boundary_t> &B){
    TRACE( std::cerr << __PRETTY_FUNCTION__ << "(\n" << i << ","  << p << ",\n" << f << "," << B << ")" << '\n'; )
    std::tuple<int,boundary_t> ret={-1,{}};
    using val_t=std::remove_cv_t<std::remove_reference_t<decltype((*p.begin())[i])>>;
    if( p.empty()||f.empty() ){ return ret; }
    std::vector<val_t> pi;
    std::vector<val_t> fi;
    fi.reserve(f.size());
    for( auto x:f ){
      if( i<x.size() ){ fi.push_back( x[i] ); }
    }
    if( f.size()<=0 ){ return ret; }
    pi.reserve(p.size());
    for( auto x:p ){
      if( i<x.size() ){ pi.push_back( x[i] ); }
    }
    std::vector<decltype(pi.begin())>pp;
    std::vector<decltype(fi.begin())>fp;
    pp.reserve(B.size());
    fp.reserve(B.size());
    TRACE( std::cerr << pi.size() << ":" << fi.size() << "\n"; )
    for( auto b:B ){
      auto bp=[b](val_t x){ return x<b; };
      pp.push_back(std::partition(pp.empty()?pi.begin():pp.back(),pi.end(),bp));
      fp.push_back(std::partition(fp.empty()?fi.begin():fp.back(),fi.end(),bp));
      NOTRACE( std::cerr << b <<":"<< pp.back()-pi.begin() << ":" << fp.back()-fi.begin() << "\n"; )
      if( pp.back()==pi.begin() && fp.back()!=fi.begin() ){
        ret={fp.back()-fi.begin(),b};
      }else if( pp.back()==pi.end() && fp.back()!=fi.end() ){
        if( std::get<0>(ret) < fi.end()-fp.back() ){
          ret={fi.end()-fp.back(),b};
        }
        break;
      }
    }
    TRACE( std::cerr << __FUNCTION__ << "=" << ret << '\n'; )
    return ret;
  }
#endif
  //     auto partcount(int i,const rows &p,const rows &f,const lex::string &s){
  //       return partcount(i,p,f,std::array<boundary_t,2>{{{s,infi},{s,supre}}});
  //     }

  static std::optional<boundary_t> choosesplit(int i, const lattice::iterator &ki, const std::set<boundary_t> &B){
    TRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << i << "," << ki.stack().predicate.expr()->stringify() << "," << B << ")" << "\n"; );
    std::optional<boundary_t> ret;
    path p=ki.path();
    for(auto b : B){
     TRACE( std::cerr << b << "\n"; );
      auto s0= p + segment(i, interval({}, b)) ;
      auto s1= p + segment(i, interval(b,{})) ;
      auto l0=ki.stack().predicate.expr().admits(s0);
      auto l1=ki.stack().predicate.expr().admits(s1);
      TRACE( std::cerr << s0 <<":"<< l0 << ", " << s1 << ":"<< l1 << "\n"; );
    }
    return ret;
  }

  // Phase2 C2b.2b: split(ki) / split(ki, i, b) below are kept intact as the
  // upstream-reference (non-coroutine) implementation -- they are still the
  // path used by the insert-time `lattice::iterator` (lval=true bypasses
  // their trigger; see PHASE2_PLAN.md C1 findings). The coroutine query
  // engine (search_leaf) now calls the decoupled `split_leaf(...)` below
  // instead, which takes (lattice&, path, optexpr, pass, fail) in place of a
  // `lattice::iterator`. See split_leaf's own comment (after split(ki,i,b))
  // for exactly what carries over and what's simplified.
  static void split(const lattice::iterator &ki){
   TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';);

    constexpr int threshhold = 2;
    if(ki.fail.size() <= threshhold){
      return;
    }
   TRACE(std::cerr << "ki.path():" << ki.path()<< '\n';);
   TRACE(std::cerr << "confluence[ki.path()]:" << confluence[ki.path()] << '\n';);

    auto hints=ki.req().expr()->hints();
    int i = 0;
#if 1
    auto p=ki.req().prefix();
    for(auto x : p )
#else // 
    for( auto x:ki.req().prefix() )
#endif
    {
      NOTRACE(std::cerr << "p:" << i << ":" << x << '\n';);
      hints[i].insert({x,infi});
      hints[i].insert({x,supre});
      ++i;
    }

    for(auto [i, x] : 
#if 0
     hints 
#else
         ki.req().expr()->hints() 
#endif
    ){
      NOTRACE(std::cerr << "hint:" << i << ":" << x << '\n';);
      if( i<ki.path().size() && ki.path()[i].is_point() ){ continue; }
      NOTRACE( choosesplit( i%ki.path(),ki,x); )
      NOTRACE( partcount0(i%ki.path(), ki.pass, ki.fail, x) );
      // C2b: re-enabled — disabled since 30911f3 ("remove broken
      // partcount()", C++20 migration); partcount was later restored but
      // this committing call stayed commented, leaving every store a single
      // leaf (no interior vertices, no pruning; see PHASE2_PLAN.md C1
      // findings). Correctness oracle: qtl::test model comparison + fuzz
      // replay + §39b/§41 store-vs-oracle checks.
      if( auto b = partcount(i%ki.path(), ki.pass, ki.fail, x); std::get<0>(b)>0 ){
        split(ki, i, std::get<1>(b));
        return;
     }
    }
  }
  
  // Nested splits (experiment): split() normally adds a boundary on the parent's column to the parent's own list, so all splits on one
  // column hang from one vertex and a search tests every leaf. With nest_splits the split leaf becomes an interior vertex of its own.
  static inline bool nest_splits=false;
  static void split(const lattice::iterator &ki, int i, const boundary_t &b){
    TRACE( std::cerr << __PRETTY_FUNCTION__ << '(' << ki << "," << i << ',' << b << ")\n"; )
    NOTRACE( std::cerr << "root:" << root << '\n'; )
    TRACE( std::cerr << "ki.path():" << ki.path() << '\n'; )
    TRACE( std::cerr << "ki.stack():" << ki.stack() << '\n'; )
      boundary_t lb={};
      boundary_t ub={};
      path p=ki.path();
    TRACE( std::cerr << "p:" << p << '\n'; )
    TRACE( std::cerr << "p.size():" << p.size() << "\n"; )
    NOTRACE( std::cerr << "confluence[p]:" << confluence[p] << "\n"; )

      if( ki.stack().size() ){
        NOTRACE( std::cerr << "ki.stack().it()" << ki.stack().it() << '\n'; )
        NOTRACE( std::cerr << "*ki.stack().it()" << *ki.stack().it() << '\n'; )
        NOTRACE( std::cerr << "ki.stack().it().it().it()" << ki.stack().it().it().it().it() << '\n'; )
	
	p += *ki.stack().it();
        NOTRACE( std::cerr << p << " = " << ki.path() << "+" << *ki.stack().it()<< '\n'; )
      }
    auto r  = std::get<0>(*ki.v());
    auto j=i%p;
    auto rp = std::stable_partition(r.begin(), r.end(), [b, j](const row &r){ return r.size()<=j || r[j] < b; });
    auto r0 = rows(r.begin(), rp);
    auto r1 = rows(rp, r.end());
    auto v0 = qtl::make_counted<vertex>(r0);
    auto v1 = qtl::make_counted<vertex>(rows(rp, r.end()));

   /**/NOTRACE(std::cerr << "r0:" << r0 << '\n';)
   /**/NOTRACE(std::cerr << "r1:" << r1 << '\n';)

      auto s0= p + segment(i, interval({}, b)) ;
      auto s1= p + segment(i, interval(b,{})) ;
      TRACE( std::cerr << s0 << " = " << p <<"+"<< segment(i, interval({}, b)) << '\n'; )
      TRACE( std::cerr << s1 << " = " << p <<"+"<< segment(i, interval(b, {})) << '\n'; )

      root[s0] = qtl::make_counted<vertex>(r0);
      root[s1] = qtl::make_counted<vertex>(r1);

      NOTRACE(std::cerr << "root:" << root << '\n';)
      NOTRACE( std::cerr << "stack().path():" <<  stack().path() << '\n'; );

     if( !ki.stack().empty()){
      auto pp=ki.stack().back().path();
      NOTRACE( std::cerr << "ki.stack().back().path():" << pp << '\n'; )
      
       NOTRACE( std::cerr << root[pp] << '\n'; );
       NOTRACE( std::cerr << *root[pp] ; );

       NOTRACE( std::cerr << std::get<1>(*root[pp]) << "[" << i << ']' << '\n'; );

       auto v=std::get<1>(*root[pp]);

	NOTRACE(
	       std::cerr << pp << ", " << i << ", " << b << " " << p << "\n";
	       if( p.size() > i ){
		 std::cerr << (b.ma()<qtl::sign(0)?p[i].u():p[i].l()) << " " << b[nullptr] << "\n";
	       }
	       
	 )
	 if( p.size() > i && (b.ma()<qtl::sign(0)?p[i].u():p[i].l())==b[nullptr] ){
#ifndef NOELIDECOLUMN
	   auto n=i%p;
	   for( auto &x:(b.ma()<qtl::sign(0))?r1:r0 ){
	     if( x.size()>n && x[n]==b.value() ){
	       x.erase(x.begin()+n);
             }
           }
#endif
	 }

       if( v.size()>i && !v[i].div().empty() && !nest_splits ){ // nest_splits: the leaf becomes an interior vertex instead (below)
         //while( v.size()<=i ){ v.push_back({}); }
         NOTRACE( std::cerr << v[i] << '\n'; );
         NOTRACE( std::cerr << v[i].div() << '\n'; );
         v[i].div().insert(b);
         TRACE( std::cerr << "root[" << p + segment(i, interval({}, b)) << "]= make_shared<vertex>(r0)\n"; )
         TRACE( std::cerr << "root["  << p + segment(i, interval(b, {})) << "]= make_shared<vertex>(r1)\n"; )

          root[p + segment(i, interval({}, b))] = qtl::make_counted<vertex>(r0);
          root[p + segment(i, interval(b, {}))] = qtl::make_counted<vertex>(r1);

	  TRACE( std::cerr << "root[pp] = " <<  root[pp] << "\n"; )
	  TRACE( std::cerr << "root["  << pp << "= make_shared<vertex>(v)\n"; )

         root[pp]=qtl::make_counted<vertex>(v);

         NOTRACE( std::cerr << std::get<1>(*root[pp])[i] << '\n'; );
	 TRACE( std::cerr << "root[" << p << "]=" << root[p] << '\n'; );
          NOTRACE(std::cerr << "root=" << root << '\n';)
	 TRACE( std::cerr << "root.erase(" << p << ")\n"; );
	  root.m->erase(p);
	 return;
       }
     }

     NOTRACE( std::cerr << "s0" << p + segment(i, interval({}, b)) << '\n'; )
     NOTRACE( std::cerr << "s1"  << p + segment(i, interval(b, {})) << '\n'; )

#if 1
      NOTRACE( std::cerr << interval(lex::string(std::string(""))) << '\n'; )
      if( b==interval(lex::scalar(std::string("")))++ ){
#ifndef NOELIDECOLUMN
	   auto n=i%p;
	   for( auto &x:r0 ){
	     if( x.size()>n && x[n]==b.value() ){
	       x.erase(x.begin()+n);
             }
           }
#endif
      }
#endif      

    NOTRACE( std::cerr << "root[" << p + segment(i, interval({}, b)) << "= make_shared<vertex>(r0)\n"; )
    NOTRACE( std::cerr << "root["  << p + segment(i, interval(b, {})) << "= make_shared<vertex>(r1)\n"; )

    root[p + segment(i, interval({}, b))] = qtl::make_counted<vertex>(r0);
    root[p + segment(i, interval(b, {}))] = qtl::make_counted<vertex>(r1);

    auto v = std::vector<splits>(i + 1);
    v[i]   = { {}, { b } };
    TRACE( std::cerr << "root[" << p << "] = qtl::make_counted<vertex>(v) \n" );
    root[p] = qtl::make_counted<vertex>(v);
    NOTRACE(std::cerr << "["<< p << "]" << '\n';)
    NOTRACE(std::cerr << "root="<< root << '\n';)
}

  // Phase2 C2b.2b: decoupled split entry point for the coroutine query
  // engine -- a refactor of split(ki)/split(ki,i,b) above that takes what
  // search_leaf has (lattice&, path, optexpr, pass/fail samples) instead of
  // a lattice::iterator. Called once, after a leaf's row loop completes
  // (mirrors upstream operator++'s "on leaf exhaustion" trigger,
  // upstream:2185-2189), so it never mutates the lattice mid-row-iteration.
  //
  // What's carried over from split(ki)/split(ki,i,b): the threshold check,
  // the hints()-driven column/boundary search via partcount, and the
  // row-partition + two-child-vertex + single-boundary-parent-vertex
  // construction (store.h ~1360-1366, ~1456-1462 above).
  //
  // What's simplified, and why it's still correct:
  //  - `p` IS the leaf's full path already: search_vertex only calls
  //    search_leaf once it has descended to a genuine leaf, building `p` by
  //    `p + segment(d,s)` at every level. split(ki,i,b)'s
  //    "if(ki.stack().size()){ p += *ki.stack().it(); }" (:1352-1359 above)
  //    existed to handle the OLD engine's `ki.path()` potentially lagging
  //    behind by one level mid-iteration -- but even there it re-ANDs the
  //    SAME interval into the SAME column (path::operator+= intersects), an
  //    idempotent no-op. There is nothing to collapse here beyond simply not
  //    needing the adjustment.
  //  - split(ki,i,b)'s "confluence" merge special case (:1382-1434 above,
  //    reachable only when the leaf's PARENT vertex already carries a
  //    division on the SAME column) needs `ki.stack().back().path()` -- the
  //    parent's path -- which a flat `path` value can't reconstruct (a path
  //    stores current per-column bounds, not a history of how they were
  //    reached). Omitting it is NOT a correctness gap: it only changes
  //    whether a new boundary is folded into an existing multi-boundary
  //    interior vertex at the parent, or becomes a new one-boundary interior
  //    vertex nested one level deeper at `p`. search_vertex's traversal
  //    recurses through interior vertices regardless of depth (choose(divs())
  //    picks a column, then recurses per segment), so either shape yields the
  //    same reachable rows -- this is a tree-shape/performance difference,
  //    not a semantic one. This is the one deliberate simplification vs. the
  //    ki-based originals.
  //  - The `#ifndef NOELIDECOLUMN` column-elision blocks in split(ki,i,b) are
  //    dead code under this build (NOELIDECOLUMN is #defined near the top of
  //    this file) and are simply omitted here, matching the originals'
  //    actual (as-built) behavior.
  //
  // Re-entrancy: `l.m` is a raw pointer into the single shared backing map
  // (every `lattice` instance's `m` points at `store::root`'s own inherited
  // std::map -- see `lattice::lattice(std::string)` above, `m=&root;`), so
  // mutating via `root[...]` here is visible to every lattice reference.
  // Safe because (a) we only run after this leaf's OWN row loop is done, so
  // no in-flight use of `r`/`i` in *this* frame survives the mutation, and
  // (b) any other in-flight frame that already fetched the old vertex holds
  // its own shared_ptr<vertex> (log() returns rows BY VALUE, decoupled from
  // the map entry), so replacing `root[p]` doesn't invalidate it; frames that
  // look the path up fresh afterward simply see the new interior structure
  // (and, since a split only partitions the leaf's own rows into two
  // disjoint children, they see the same total rows either way).
  static void split_leaf(const lattice &l, const path &p, const qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> &e, const sample<row> &pass, const sample<row> &fail){
    TRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << p << ")\n"; )
    constexpr int threshhold = 2; // mirrors split(ki)'s threshhold, store.h ~1294 above
    if( fail.size() <= threshhold ){ return; }
    if( !e.has_value() ){ return; }
    auto hints = e.value().hints();
    for( auto [i, x] : hints ){
      if( i<(int)p.size() && p[i].is_point() ){ continue; } // already pinned by an ancestor split
      if( auto b = partcount(i, pass, fail, x); std::get<0>(b) > 0 ){
        auto bnd = std::get<1>(b);
        auto v   = (*(l.m))[p];
        auto r   = v->log();
        auto rp  = std::stable_partition(r.begin(), r.end(), [bnd, i](const row &rw){ return rw.size()<=i || rw[i] < bnd; });
        auto r0  = rows(r.begin(), rp);
        auto r1  = rows(rp, r.end());
        root[p + segment(i, interval({}, bnd))] = qtl::make_counted<vertex>(r0);
        root[p + segment(i, interval(bnd, {}))] = qtl::make_counted<vertex>(r1);
        auto nv = std::vector<splits>(i + 1);
        nv[i]   = { {}, { bnd } };
        TRACE( std::cerr << "split_leaf: root[" << p << "] -> interior on column " << i << " at boundary " << bnd << "\n"; )
        root[p] = qtl::make_counted<vertex>(nv);
        return;
      }
    }
  }

   static void dumpsharedmap(){
     auto m=root.m;
     std::cerr << "m=" << m << "\n"; 
	std::cerr << m->size() << ": " << m->max_size() << "\n"; 
	for( auto x:*m ){
	     std::cerr << '{' << x.first << ", " << x.second  << "}" << '\n';
	}
       std::cerr << (*m)[{}] << "\n";
   }
   static void dumpconfluence(){
   NOTRACE( std::cerr << "confluence:" << qtl::store::confluence << "\n"; );
   NOTRACE( operator<<(std::cerr << "confluence:",qtl::store::confluence) << "\n"; ); 
  }


   static  path trace_path;
   static  row trace_row;
  #define BASE_T recursive_generator<qtl::row>
   class lval:public BASE_T {
     using base_t = BASE_T;
#undef BASE_T
     //      std::vector<lex::string>prefix;
     //      path prefix;
     //      std::shared_ptr<class trie> t;
   public:
     std::shared_ptr<class lattice> l;
     path::requirements  predicate;
     //lval(const std::vector<std::string> &v={}):prefix(v){}
     //     lval(const std::vector<lex::string> &v={},const expr &e={}):prefix(v),predicate(e),t(tp){
     /*static constexpr*/ auto co_search_leaf(const rows &r)-> recursive_generator<qtl::row>{
       TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
      for( auto i:r ){
	if( (path(),i).satisfies(this->predicate) == kleen::T ){
	  trace_row=i;
	  co_yield i;
	}else{
	  // TRACE(std::cerr << "fail(" << i << ")" << '\n';)
        }
      }
    TRACE( std::cerr << __FUNCTION__ << " co_return;\n"; )
      co_return;
    };
    /*static*/ auto co_search_vertex(path p)->recursive_generator<qtl::row>{ // C2a: by value (see search_vertex)
      TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
    NOTRACE(std::cerr << l->m << '\n';)
    NOTRACE(std::cerr << *l->m << '\n';)
      auto v=(*(this->l->m))[p];
      trace_path=p;
	TRACE(std::cerr << v << '\n';)
    NOTRACE(std::cerr << *v << '\n';)
    NOTRACE(std::cerr << !v << '\n';)
      //    if( !v ){ co_return; };
    if( v->is_leaf() ){
      co_yield co_search_leaf(v->log());
    }else{
      TRACE(std::cerr <<  qtl::type_name<decltype(*v)>() << "\n"; )
      TRACE(std::cerr <<  qtl::type_name<decltype(v->divs())>() << "\n"; )
	auto d=choose(v->divs());
	for( auto s:v->divs()[d] ){
	  TRACE(std::cerr <<  qtl::type_name<decltype(s)>() << "\n"; ) 
          TRACE(std::cerr << s << "\n"; )
	  TRACE(std::cerr << p+segment(d,s) << "\n"; )
	    co_yield co_search_vertex(p+segment(d,s));
	}
    }
    TRACE( std::cerr << __FUNCTION__ << " co_return;\n"; )
    co_return;
  };



     auto prefix(){
       return predicate.prefix();
     }
   lval(const row &p,  const optexpr &e):lval(path::requirements(p,e)){}
   lval(const path::requirements &r) : predicate(r), l(rp){
     NOTRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << &tr << " : " << t.use_count() << ":" << t.get() << ")\n";)
       /*NO*/TRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << r << ")" << "\n"; );

      /**/NOTRACE(if(e.has_value()){ std::cerr << __FUNCTION__ << '(' << e.value().stringify() << ")\n"; })
     }
   lval(const expr &e)
       : predicate((std::vector<lex::scalar>){}, e)
       , l(rp){
       //t=&trie;
       TRACE( std::cerr << __PRETTY_FUNCTION__ << "\n"; )
       TRACE( std::cerr << __FUNCTION__ << ".predicate=" << this->predicate << "\n"; )
     }
     lval(const lval &l):lval(l.predicate){
       TRACE( std::cerr << __PRETTY_FUNCTION__ << "\n"; )
	 TRACE( std::cerr << __FUNCTION__ << ".predicate=" << this->predicate << "\n"; )
     }
#if 0
     lval operator=(const lval&l){
       TRACE( std::cerr << __PRETTY_FUNCTION__ <<  "\n"; )
       return lval(l);
     }
#endif
     operator std::vector<std::shared_ptr<class lattice>>() const {
       std::vector<std::shared_ptr<class lattice>> ret;
       for(auto x : *l){
	 ret.push_back(l);
       }
       return ret;
     }
     auto operator[](const expr &e){
      /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << e.stringify() << ')' << '\n';)
	 auto ret = *this;
      /**/NOTRACE(
	   if(ret.predicate.expr().has_value()){
	     std::cerr << ret.predicate.expr()->stringify() << ' := ' << '\n';
	   })
       conjoin(ret.predicate.expr(), e);
      /**/NOTRACE(std::cerr << ret.predicate.expr().has_value() << ": " << ret.predicate.expr()->stringify() << '\n';)
       return ret;
     }
     auto operator[](const row &v){
       auto ret               = *this;
       ret.predicate.prefix() = ret.predicate.prefix() + v;
       return ret;
     }
     void operator=(const row  &v){
       /*NO*/TRACE(std::cerr << __PRETTY_FUNCTION__ << "(";
	     std::cerr << predicate << ",";
	     std::cerr << v;
	     std::cerr << ")\n";
      )
       NOTRACE(std::cerr << "l=" << l << '\n';)
       NOTRACE(std::cerr << "*l=" << *l << '\n';)

      if( v.size() ){     
	auto ll=(*this)[v];
	/*NO*/TRACE( std::cerr << "ll.predicate=" << ll.predicate << '\n'; );
	/*NO*/TRACE( std::cerr << "ll.l=" << ll.l << '\n'; );
	/*NO*/TRACE(std::cerr << "l=" << l << '\n';)
	  /*NO*/TRACE(std::cerr << "*l=" << *l << '\n';)
	  /*NO*/TRACE(std::cerr << "l->size()=" << l->size() << '\n';)
#if 0
	  TRACE( std::cerr << "this=" << *this << "\n";  );
	  /*
Undefined symbols for architecture x86_64:
  "qtl::store::trace_path", referenced from:
      qtl::operator<<(std::__1::basic_ostream<char, std::__1::char_traits<char> >&, qtl::store::lval::iterator const&) in test-ba4671.o
  "qtl::store::trace_row", referenced from:
      qtl::operator<<(std::__1::basic_ostream<char, std::__1::char_traits<char> >&, qtl::store::lval::iterator const&) in test-ba4671.o
ld: symbol(s) not found for architecture x86_64
	  */
#endif

	ll=row();

	//TRACE( std::cerr << "this=" << *this << "\n"; );
	
	/*NO*/TRACE( std::cerr << "ll.l=" << ll.l << '\n'; );
	/*NO*/TRACE(std::cerr << "l=" << l << '\n';)
	  /*NO*/TRACE(std::cerr << "*l=" << *l << '\n';)
	  /*NO*/TRACE(std::cerr << "l->size()=" << l->size() << '\n';)
	return;
      }
      auto p = lattice::iterator(predicate,true);
       NOTRACE(std::cerr << "root:" << root << "\n";);
       NOTRACE(std::cerr << "v " << v << " p.path() " << p.path() << "\n";);
       NOTRACE(std::cerr << "*p.v()" << *p.v() << "\n";);
       NOTRACE(std::cerr << "v%p.path() " << (prefix() + v) % p.path() << "\n";);
       assert(p.v()->is_leaf());
       NOTRACE(std::cerr << "std::get<0>(*p.v()):" << std::get<0>(*p.v()) << "\n";);
       { const row t=(prefix() + v) % p.path(); questrel::in_segment in_file; std::get<0>(*p.v()).push_back(t); sorted_leaves=false; if( img ){ img->sorted=0; } } // only the stored copy is made in the file
       NOTRACE(std::cerr << "std::get<0>(*p.v()):" << std::get<0>(*p.v()) << "\n";);
       NOTRACE(std::cerr << "*p.v()" << *p.v() << "\n";);
       NOTRACE(std::cerr << "root:" << root << "\n";);
     }

     void operator=(const std::nullptr_t &n){
      auto p = lattice::iterator(predicate,true);
      NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n'; )
       assert(p.v()->is_leaf());
      NOTRACE( std::cerr << *p.v() << '\n'; )
      auto d=(prefix()) % p.path();
      NOTRACE( std::cerr <<  prefix() << " % " << p.path()<< "=" << d << "\n"; );
      auto v= std::get<0>(*p.v());
      v.erase(std::remove(v.begin(),v.end(),d),v.end());
      NOTRACE( std::cerr << *p.v() << '\n'; )
      std::get<0>(*p.v())=v;
      NOTRACE( std::cerr << *p.v() << '\n'; )
     }
     class iterator:public
     #if 0
     base_t::iterator
     #else
     std::optional<recursive_generator<qtl::row>>
     #endif
     {
       using base_coro=std::optional<recursive_generator<qtl::row>>;
       using base_iterator=base_t::iterator;
       // using base_iterator::base_iterator;
     using base_coro::base_coro;
       const lval* B;
       base_iterator base_it;
#if 0
       /*
 ==49366==ERROR: AddressSanitizer: heap-use-after-free on address 0x6190000447a0 at pc 0x000100f7dbfd bp 0x7ffeeeeb6b40 sp 0x7ffeeeeb6b38 
freed by thread T0 here:
    #5 0x100f76482 in recursive_generator<qtl::row>::~recursive_generator() /Users/dmi/github/questrel/dtree.coroutine/./cppcoro/recursive_generator.hpp:205:3
    #6 0x100f733d3 in qtl::store::lval::iterator::begin() /Users/dmi/github/questrel/dtree.coroutine/./qtl/store.h:2945:10
       */
#else
       //       std::optional<recursive_generator<qtl::row>> coro;
       /*
./qtl/store.h:3363:94: error: call to implicitly-deleted copy constructor of 'store::lval::iterator'
        iterator(const model::lval::iterator &m, const store::lval::iterator &s):m(m),s(s){}
                                                                                             ^ ~
./qtl/store.h:2937:47: note: copy constructor of 'iterator' is implicitly deleted because field 'coro' has a deleted copy constructor
       recursive_generator<qtl::row> coro;
                                              ^
./cppcoro/recursive_generator.hpp:201:3: note: 'recursive_generator' has been explicitly marked deleted here
                recursive_generator(const recursive_generator& other) = delete;
*/
       
#endif
     public:
#if 0
       iterator(const lval *b,const recursive_generator<qtl::row> &c):B(b),base_coro(c),base_it(base_coro.begin()){
	 TRACE( std::cerr << 
		__PRETTY_FUNCTION__ << "(" << b << "," /* << p */ << ")" <<  "\n"; )
         TRACE( std::cerr << "m_promise=" << this-> m_promise << "\n"; )
	 //	 return( search_vertex(*B.l,{},B.predicate.expr()).begin() );
       }
#endif
       iterator(const lval *b,const lattice &l,const path &p,const qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> &e):B(b),base_coro(std::in_place,dedup_search(l,p,e,b->predicate.prefix())),base_it(base_coro::value().begin()){
	 TRACE( std::cerr << 
		__PRETTY_FUNCTION__ << "(" << b << "," /* << p */ << ")" <<  "\n"; )
	   TRACE( std::cerr << "m_promise=" << base_coro::value().m_promise << "\n"; )
	 //	 return( search_vertex(*B.l,{},B.predicate.expr()).begin() );
       }
       iterator():base_it(nullptr){
       }
       iterator begin(){
	 TRACE( std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n"; )
	   //  coro=search_vertex(*(B->l),{},B->predicate.expr());
	   auto i=iterator(B,*(B->l),{},B->predicate.expr());
	 //         TRACE( std::cerr << "i.m_promise=" << i.m_promise << "\n"; )
  return i;
  //         return iterator(B,search_vertex(*(B->l),{},B->predicate.expr()).begin().m_promise);
	 //	 TRACE( std::cerr << "m_promise=" << this-> m_promise << "\n"; )
	 //	 TRACE( std::cerr << __FUNCTION__ << " return *this;\n"; )
	 //	 return *this;
       }
       iterator end(){
	 TRACE( std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n"; )
	 return iterator();
	 //	 return *this;
       }
       bool operator!=(const iterator &r){
	 return base_it != r.base_it;
       }
       iterator & operator++(){
	 ++base_it;
	 return *this;
	 /*
./qtl/store.h:3004:10: error: call to implicitly-deleted copy constructor of 'qtl::store::lval::iterator'
         return *this;
                ^~~~~
./qtl/store.h:2932:21: note: copy constructor of 'iterator' is implicitly deleted because base class 'std::optional<recursive_generator<qtl::row>>' has a deleted copy constructor
     class iterator:public
                    ^
/usr/local/Cellar/llvm/12.0.0/include/c++/v1/optional:689:41: note: explicitly defaulted function was implicitly deleted here
    _LIBCPP_INLINE_VISIBILITY constexpr optional(const optional&) = default;
                                        ^
/usr/local/Cellar/llvm/12.0.0/include/c++/v1/optional:587:7: note: copy constructor of 'optional<recursive_generator<qtl::row>>' is implicitly deleted because base class '__optional_sfinae_ctor_base_t<recursive_generator<qtl::row>>' (aka '__sfinae_ctor_base<is_copy_constructible<recursive_generator<row>>::value, is_move_constructible<recursive_generator<row>>::value>') has a deleted copy constructor
    , private __optional_sfinae_ctor_base_t<_Tp>
      ^

	 */
       }
       decltype(auto) operator *(){ // the stored row, not a copy: valid until ++
	 return *base_it;
       }
     }; /* end class store::lval::iterator */
     friend std::ostream &operator<<(std::ostream &os, const store::lval::iterator &i){
       return os << trace_path << ":" << trace_row;
     }
     iterator begin(){
	 TRACE( std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n"; )
	   return iterator(this,*(this->l),{},this->predicate.expr());
     }
     iterator end(){
	 TRACE( std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n"; )
	   return iterator();
     }
     // Span search (span branch): fn(const row *first, size_t n) for each stretch of matching rows, the same rows in the same
     // order as begin()..end(); see store::span_search.
     template<class F> void for_each_span(F &&fn){
       const auto e = this->predicate.expr(); const row pre = this->predicate.prefix();
       span_search(*(this->l), e, pre, fn);
     }
   }; /* end class store::lval */
public:
   /* index by expression or vector */
   lval operator[](const expr &e){
    return lval(e);
  }
  lval operator[](const std::vector<lex::scalar> &v){
    assert(!lval(v).predicate.expr().has_value());
    return lval(v);
  }
  lval operator[](const std::string &v){
    std::vector<lex::scalar> c={v};
    return lval(c);
  }
  template<class V=std::vector<lex::string>>
    lval operator[](const V &v){
    std::vector<lex::scalar> c;
    c.reserve(v.size());
    for( auto x:v ){
      c.push_back(x);
    }
    assert(!lval(c).predicate.expr().has_value());
    return lval(c);
  }
  lval operator[](const lex::string &s){
    std::vector<lex::scalar> c;
    c.reserve(1);
    c.push_back(s);
    assert(!lval(c).predicate.expr().has_value());
    return lval(c);
  }
  auto begin(){
   /**/NOTRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
    return root.begin();
  }
  auto end(){
    return root.end();
  }
  inline std::ostream& write(std::ostream &os, int indent = 0)const{
    os << root;
    return os;
  }
  inline std::ostream& write()const{
    return write(std::cout);
  }
  // A store in a mapped file. create(): the (empty) store is built in FILE from now on. open(): the store in FILE is used at once, with
  // nothing read or converted; read-only opening maps it privately, so queries cannot change the file. close(): everything is in the file.
  struct image { char magic[16]; uint32_t sizes[8]; lattice::base_map map; uint32_t sorted; };
  static inline image *img=nullptr;
  // Sorted leaves (experiment): while sorted_leaves is set, every leaf's rows are in ascending order, so a search can skip any stretch
  // of a leaf whose first-column values the query rules out (search_leaf). Inserting clears it; sort_leaves() sets it; splits keep it.
  static inline bool sorted_leaves=false;
  static void sort_leaves(){
    for( auto &[p,v] : *root.m ){ if( v && v->is_leaf() ){ auto &r=v->log(); std::sort(r.begin(),r.end()); } }
    sorted_leaves=true; if( img && !questrel::segment::read_only ){ img->sorted=1; }
  }
  static void sizes_of(uint32_t *s){ uint32_t t[8]={sizeof(image),sizeof(vertex),sizeof(row),sizeof(lex::scalar),sizeof(path),sizeof(splits),sizeof(boundary_t),sizeof(std::string)}; memcpy(s,t,sizeof t); }
  static void create(const std::string &f){
    if( questrel::segment::a ){ throw std::runtime_error("a store file is already open"); }
    ::unlink(f.c_str());
    questrel::segment::read_only=false;
    questrel::segment::a=new questrel::shared_memory_allocator<char>(f.c_str());
    questrel::segment::a->hold();
    auto i=new (questrel::segment::a->allocate(sizeof(image))) image();
    memcpy(i->magic,"DTREE-MAPPED-1\0",16); sizes_of(i->sizes);
    questrel::segment::a->set_root(reinterpret_cast<char*>(i));
    root.m=rp->m=&i->map; img=i; sorted_leaves=false;
  }
  static void open(const std::string &f, bool read_only=true){
    if( questrel::segment::a ){ throw std::runtime_error("a store file is already open"); }
    if( ::access(f.c_str(),R_OK) ){ throw std::runtime_error("cannot read "+f); }
    auto a=new questrel::shared_memory_allocator<char>(f.c_str(),read_only);
    auto i=reinterpret_cast<image*>(a->get_root()); uint32_t s[8]; sizes_of(s);
    if( !i || memcmp(i->magic,"DTREE-MAPPED-1\0",16) || memcmp(i->sizes,s,sizeof s) ){ throw std::runtime_error(f+" is not a dtree file made by a program with this data layout"); }
    questrel::segment::read_only=read_only; questrel::segment::a=a; questrel::register_with_leak_checker(a);
    if( !read_only ){ a->hold(); }
    root.m=rp->m=&i->map; img=i; sorted_leaves=i->sorted;
  }
  static void close(){
    if( auto a=questrel::segment::a ){
      if( questrel::segment::read_only ){ // a reader's splits live in ordinary memory, linked into the private copy of the file: free them
        auto &M=*root.m;
        for( auto it=M.begin(); it!=M.end(); ){
          if( !questrel::segment::in_range(&*it) ){ it=M.erase(it); continue; }
          if( it->second && !questrel::segment::in_range(it->second.get()) ){ it->second=nullptr; }
          ++it;
        }
      }
      if( !questrel::segment::read_only ){ a->release(); } a->close(); delete a; questrel::segment::a=nullptr; root.m=rp->m=&root; img=nullptr; }
  }
  void save(const std::string &f="store.dat"){
    //TRACE(
    std::cerr << __PRETTY_FUNCTION__ << '\n';
    //);
    NOTRACE( std::cerr << "rp=" << rp << '\n'; );
    NOTRACE( std::cerr << "*rp=" << *rp << '\n'; );
    NOTRACE( std::cerr << "this=" << this << '\n'; );
    NOTRACE( std::cerr << "*this=" << *this << '\n'; );
    rp->save(f);
 }

  void get(const std::string &f="store.dat"){
    //TRACE(
    std::cerr << __PRETTY_FUNCTION__ << '\n';
    //);
    rp->get(f);
  }

template <class T0,class T1>
friend std::ostream& operator<<(std::ostream& os, const std::pair<T0,T1>& obj){
  // os << boost::core::demangle(typeid(obj).name()) ;
  using namespace qtl;
  qtl::ios_base::fmtflags f;
  os >> f;
  //  if( f.verbosity>qtl::ios_base::fmtflags::generic ){
  //    os << "std::pair";
  //  }else{
  os << boost::core::demangle(typeid(obj).name());
  //  }
  os << "{"_r << obj.first <<  /*s.sep0*/ ", "_r << obj.second << "}"_r /* << s.sep1 "\n" */ ;
  return os;
}
  void cosearch(const expr &e){
    TRACE(std::cerr << __PRETTY_FUNCTION__ << '(' << e.stringify() << ')' << '\n';)
    qtl::store s;
#if 0
    for( auto x:coiterate(s[e]) ){
      std::cerr << x << "\n";
    }
#endif
    // C2a: materialize an lvalue for the by-ref `e` param — the expr→optexpr
    // conversion at the old call was a dangling temporary; `p` is by value.
    qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> oe(e);
    const auto re = oe.range_form();
    for( auto x:search_vertex(root,{},oe,re) ){
      std::cerr << x << "\n";
    }
  }
  void cosearch(lval l){
    TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
      TRACE(std::cerr << l.begin() << '\n';)    
    TRACE(std::cerr << l.end() << '\n';)    
    for( auto i=l.begin();i!=l.end(); ++i ){
      std::cerr <<  qtl::type_name<decltype(*i)>() << "\n"; 
      std::cerr << *i << "\n";
      //      auto j=(i->second)->begin();
      //      std::cerr << *j << "\n";
    }
  }

#if 0
  cppcoro::generator<qtl::row> coiterate(lval l){
#undef TRACE
#define TRACE(x) x
    TRACE(std::cerr << __PRETTY_FUNCTION__ << '\n';)
      std::cerr <<  qtl::type_name<decltype(l.begin())>() << "\n"; 
    /* TRACE(std::cerr << l.begin() << '\n';)    */
    /*TRACE(std::cerr << l.end() << '\n';)   */
    std::cerr <<  qtl::type_name<decltype(l)>() << "\n"; 
      for( auto i:l.begin().stack()[0] ){ 
	      std::cerr <<  qtl::type_name<decltype(i)>() << "\n"; 
	      std::cerr << i;
      }
     
    for( auto i=l.begin();i!=l.end(); ++i ){
      std::cerr <<  qtl::type_name<decltype(i)>() << "\n"; 
      co_yield  *i;
    }
    TRACE( std::cerr << __FUNCTION__ << " co_return;\n"; )
    co_return;
  }
#endif
  // Duplicate removal (speed branch). A query can return a row twice in two ways: a leaf holds the same row twice (insert
  // appends without looking), or the search reaches one leaf by two routes (a vertex split on more than one column makes the
  // lattice a DAG). So: a leaf already read in this query is skipped (by address; the vertices are held so an address is not
  // reused while the query runs), and within a leaf rows are compared by a hash of their bytes, then exactly. Only once the
  // search has passed a vertex split on two or more columns, where two different leaves might hold the same row, are rows also
  // checked across leaves as before, by their encoded bytes. Rows found before that come from parts of the space the DAG
  // vertex does not cover, so they cannot repeat there.
  struct fastpred;
  struct dedup_state{
    bool fp_tried=false;
    std::shared_ptr<fastpred> fp; // the query's fast predicate, compiled once per search (speed3)
    std::unordered_set<const void*> leaves;
    std::vector<qtl::counted_ptr<vertex>> keep;
    bool dag=false;
    std::unordered_set<std::string> seen;
  };
  static size_t row_hash(const row &r){
    size_t h=r.size();
    for( const auto &x:r ){ const auto &b=x._this.view_(); h = h*1000003u ^ std::hash<std::string_view>{}(std::string_view(b.data(),b.size())); }
    return h;
  }
  // C2a: `p` is BY VALUE — coroutine parameters taken by reference are the
  // classic C++20 trap: the frame outlives the call expression, so a ref
  // bound to a temporary (`{}` at the lval::begin() boundary; argument
  // temporaries like `p+segment(..)` are NOT lifetime-extended by range-for
  // before C++23/P2718) dangles on the first resume after suspension.
  // `l` and `e` stay by reference deliberately: they must chain to an owner
  // that outlives the generator — `l` is the store's lattice member; `e` is
  // dedup_search's by-value copy (interior frames nest inside its lifetime).
  // Outermost callers must pass lvalues for `e`.
  static  recursive_generator<qtl::row> search_vertex(const lattice &l,path p,const qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> &e, const qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> &re, dedup_state *ds=nullptr){
    ++traversal_stats::vertices_visited;
    TRACE(std::cerr << __PRETTY_FUNCTION__ << " " << __LINE__ << '\n';)
      TRACE(std::cerr << "l.m=" << l.m << '\n';)
      TRACE(std::cerr << "*l.m=" << *l.m << '\n';)
      // find, not operator[]: a lookup must not leave a null entry behind (an
    // empty store has no vertex at all, and save() cannot write a null one)
    auto at=(*(l.m)).find(p);
    if( at==(*(l.m)).end() || !at->second ){ co_return; }
    auto v=at->second;
    TRACE(std::cerr << "v=" << v << '\n';)
      TRACE(std::cerr << "*v=" << *v << '\n';)
      TRACE(std::cerr << "!=" << !v << '\n';)
      //    if( !v ){ co_return; };
    if( v->is_leaf() ){
      co_yield search_leaf(l,p,e,ds,v); // speed5: the vertex just found, not a second lookup by path
    }else{
      if( ds && !ds->dag ){ size_t n=0; for( const auto &s:v->divs() ){ n += !s.div().empty(); } if( n>1 ){ ds->dag=true; } }
      TRACE(std::cerr <<  qtl::type_name<decltype(*v)>() << "\n"; )
      TRACE(std::cerr <<  qtl::type_name<decltype(v->divs())>() << "\n"; )
	auto d=choose(v->divs());
	const fastpred *fp = vertex_fastpred(e, ds); // speed3: children tested on their split interval, before the path is built
	const splits &sp = v->divs()[d];
	auto it = sp.begin();
	fast_hull_t h; if( fp && fast_seek ){ h = fast_hull(*fp, d); } // speed4: seek (see fast_hull)
	size_t below = 0;
	if( h.lo ){
	  auto lb = sp.div().lower_bound(boundary_t(*h.lo, qtl::sign(qtl::sign::minus)));
	  if( fast_vertices == 2 ){ below = std::distance(sp.div().begin(), lb); }
	  else if( lb != sp.div().begin() ){ it = splits::iterator(&sp, std::prev(lb), false); }
	}
	for( size_t k = 0; it != sp.end(); ++it, ++k ){
	  auto s = *it;
	  const bool above = h.hi && usable_bound(s.l().value()) && cmp_scalar(s.l().value(), *h.hi) > 0;
	  if( above && fast_vertices != 2 ){ break; }
	  if( above || k < below ){ ++vx_seek_skipped; if( fast_admit(*fp, p, d, &s) ){ ++vx_seek_wrong; } continue; }
	  if( fp ){
	    ++vx_fast;
	    const bool pruned = !fast_admit(*fp, p, d, &s);
	    if( fast_vertices == 2 ){ const bool g = re.admits(p+segment(d,s)) == kleen::F; if( pruned && !g ){ ++vx_only_fast; } if( !pruned && g ){ ++vx_only_general; } }
	    if( pruned ){ ++vx_fast_pruned; ++traversal_stats::vertices_pruned; continue; }
	  }
	  TRACE(std::cerr <<  qtl::type_name<decltype(s)>() << "\n"; )
          TRACE(std::cerr << s << "\n"; )
	  auto p2 = p+segment(d,s);
	  TRACE(std::cerr << p2 << "\n"; )
	  if( !fp ){ ++vx_general; if( re.admits(p2) == kleen::F ){ ++traversal_stats::vertices_pruned; continue; } }
	  co_yield search_vertex(l, p2, e, re, ds);
	}
    }
#if 0
    // Flattened form (avoids nested co_yield) — kept for reference.
    // Required workaround when std20_recursive_generator only supported flat
    // (value-only) generators. Now that the generator uses the correct
    // m_root/m_parentOrLeaf chain (see qtl/std20_recursive_generator.hpp),
    // the idiomatic co_yield nested_gen form above works correctly.
    if( v->is_leaf() ){
      for( auto r : search_leaf(v->log(),e) ) co_yield r;
    }else{
      auto d=choose(v->divs());
      for( auto s:v->divs()[d] ){
        for( auto r : search_vertex(l, p+segment(d,s),e) ) co_yield r;
      }
    }
#endif
    TRACE( std::cerr << __FUNCTION__ << " co_return;\n"; )
    co_return;
  }
  // C2a: `p` and `e` BY VALUE — this is the outermost coroutine entry point
  // (lval::begin() constructs it with a `{}` temporary path); the frame must
  // own its inputs. `l` stays by reference: the store's lattice member
  // outlives every query generator. See search_vertex's comment.
  // `prefix`: only rows that begin with it are in view. The search itself does
  // not look at it, so every row is checked here (by value: coroutine param).
  static recursive_generator<qtl::row> dedup_search(const lattice &l, path p, qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> e, qtl::row prefix){
    // F11 short-term: the lattice is a DAG (see CODEBASE_GUIDE.md), so the
    // same row can be reached via more than one path, making dedup
    // necessary for correctness -- but a std::set<qtl::row> holds a full
    // copy of every distinct row for the whole query, defeating streaming.
    // Store the memcmp-ordered encoded bytes instead (row -> lex_t ->
    // lex::string -> std::string is the existing canonical
    // persistence/comparison encoding used throughout the codebase, e.g.
    // vertex::operator lex::string() at lattice.h:399-401; row::operator
    // lex::string() at row.h:295-299 is the same chain for row): byte
    // equality on the canonical encoding is exactly row equality, and an
    // unordered_set of the encoded strings is cheaper to hash/compare than
    // qtl::row's element-wise operator< (row.h:272-275, used by std::set).
    // Speed branch: the duplicates are removed in search_leaf (see dedup_state), not by encoding every row here.
    dedup_state ds;
    const auto re = e.range_form(); // what interior vertices are tested against
    for( auto &r : search_vertex(l,p,e,re,&ds) ){ // by reference: the row stored in the leaf
      if( r.size() < prefix.size() || !std::equal(prefix.begin(), prefix.end(), r.begin()) ){ continue; }
      co_yield r;
    }
    TRACE( traversal_stats::print(std::cerr); )
  }
  // Phase2 C2b.2a: search_leaf now takes (lattice&, path, optexpr) instead of
  // (rows, optexpr) -- it looks the vertex up itself via (l, p), matching
  // search_vertex's own lookup pattern. This is prerequisite plumbing for the
  // decoupled split_leaf entry point (C2b.2b), which needs the same (l, p) to
  // mutate the lattice. This step also accumulates upstream-style pass/fail
  // samples (mirrors the non-coroutine engine's lattice::iterator::pass/fail
  // bookkeeping -- store.h ~908 above; upstream:2160-2168's operator++ does
  // the same accumulation) but does NOT call split yet (that's C2b.2b) --
  // NO BEHAVIOR CHANGE in this step.
  // NOTE: `(path(),i)` below -- an EMPTY path, not `p` -- is deliberate and
  // UNCHANGED from before: this is the per-ROW precision check, which must
  // use the row's own point values. Substituting `p` here would replace the
  // row's actual value with the leaf's (coarser) admitted interval and could
  // wrongly admit rows that merely share the leaf's interval but differ in
  // value -- see PHASE2_PLAN.md C2b step 2 notes.
  // Fast row test (speed branch). Most queries compare columns with literals: col OP lit or lit OP col, OP one of = != < <= > >=,
  // joined by AND and OR. For those, a row is tested by comparing the encoded values directly (the same order the interval
  // evaluator uses), instead of building a path of point intervals from the row and running the general evaluator over it.
  // A row whose column is missing or null goes to the general evaluator, so three-valued results are unchanged.
  // fast_rows: 0 off, 1 on, 2 on and every fast result checked against the general evaluator (disagreements in fast_mismatch).
  static inline int fast_rows = 1;
  static inline long fast_used = 0, fast_fallback = 0, fast_mismatch = 0;
  // Leaf reads (speed5). leaf_exact: 0 off, 1 on. When the fast predicate is exact on column 0 (see fast_exact0), a row inside the
  // stretch fast_range0 found satisfies it whenever its column 0 is present and not null, so it is not tested again (leaf_exact_rows).
  // With fast_rows == 2 such rows are still checked with the general evaluator, and a disagreement counts in fast_mismatch.
  static inline int leaf_exact = 1;
  static inline long leaf_exact_rows = 0;
  struct fastpred{
    int kind = 0;               // 0 comparison, 1 and, 2 or
    qtl::op o{};
    size_t col = 0;
    lex::scalar v;
    bool flip = false;          // the literal is on the left
    std::vector<fastpred> sub;
  };
  template<class N> static bool fast_compile(const N &t, fastpred &f){
    switch( t.o ){
    case qtl::op::logical_and: case qtl::op::logical_or:{
      if( t.branches.empty() ){ return false; }
      f.kind = t.o == qtl::op::logical_and ? 1 : 2;
      for( const auto &b:t.branches ){ fastpred s; if( !fast_compile(b, s) ){ return false; } f.sub.push_back(std::move(s)); }
      return true;
    }
    case qtl::op::equal_to: case qtl::op::not_equal_to: case qtl::op::less: case qtl::op::less_equal: case qtl::op::greater: case qtl::op::greater_equal:{
      if( t.branches.size() != 2 ){ return false; }
      auto lit = [](const auto &x){ return x.o == qtl::op::lit && x.branches.empty() && x.cachevalue && x.cachevalue->is_point(); };
      auto col = [](const auto &x){ return x.o == qtl::op::column && x.branches.empty() && x.identifier && !x.identifier->empty()
                                           && std::all_of(x.identifier->begin(), x.identifier->end(), [](char c){ return c >= '0' && c <= '9'; }); };
      const auto &a = t.branches[0], &b = t.branches[1];
      if( col(a) && lit(b) ){ f.col = std::stoul(*a.identifier); f.v = b.cachevalue->l().value(); f.flip = false; }
      else if( lit(a) && col(b) ){ f.col = std::stoul(*b.identifier); f.v = a.cachevalue->l().value(); f.flip = true; }
      else{ return false; }
      f.kind = 0; f.o = t.o; return true;
    }
    default: return false;
    }
  }
  static std::optional<bool> fast_eval(const fastpred &f, const row &r){
    if( f.kind ){
      bool any = false;
      for( const auto &s:f.sub ){
        auto x = fast_eval(s, r); if( !x ){ return std::nullopt; }
        if( f.kind == 1 && !*x ){ return false; }
        if( f.kind == 2 && *x ){ any = true; break; }
      }
      return f.kind == 1 ? true : any;
    }
    if( f.col >= r.size() || r[f.col].is_null() ){ return std::nullopt; }
    int c = static_cast<const lex::number&>(r[f.col]).cmp(f.v); c = (c > 0) - (c < 0); if( f.flip ){ c = -c; }
    switch( f.o ){
    case qtl::op::equal_to: return c == 0;
    case qtl::op::not_equal_to: return c != 0;
    case qtl::op::less: return c < 0;
    case qtl::op::less_equal: return c <= 0;
    case qtl::op::greater: return c > 0;
    case qtl::op::greater_equal: return c >= 0;
    default: return std::nullopt;
    }
  }
  // The stretch [lo,hi) of a sorted leaf where column 0 can satisfy a fast predicate (rows sort by column 0 first; a row without
  // column 0 sorts first and never satisfies a comparison on it). AND intersects, OR takes the hull, other columns leave it open.
  static std::pair<size_t,size_t> fast_range0(const fastpred &f, const rows &r){
    const size_t n = r.size();
    auto lt = [](const row &x, const lex::scalar &v){ return x.empty() || static_cast<const lex::number&>(x[0]).cmp(v) < 0; };
    auto le = [](const row &x, const lex::scalar &v){ return x.empty() || static_cast<const lex::number&>(x[0]).cmp(v) <= 0; };
    auto lower = [&](const lex::scalar &v){ size_t a=0, b=n; while( a<b ){ size_t m=a+(b-a)/2; if( lt(r[m],v) ){ a=m+1; }else{ b=m; } } return a; };
    auto upper = [&](const lex::scalar &v){ size_t a=0, b=n; while( a<b ){ size_t m=a+(b-a)/2; if( le(r[m],v) ){ a=m+1; }else{ b=m; } } return a; };
    if( f.kind == 1 || f.kind == 2 ){
      size_t lo = f.kind==1 ? 0 : n, hi = f.kind==1 ? n : 0;
      for( const auto &s:f.sub ){ auto [a,b] = fast_range0(s, r); if( f.kind==1 ){ lo=std::max(lo,a); hi=std::min(hi,b); }else if( a<b ){ lo=std::min(lo,a); hi=std::max(hi,b); } }
      return lo<hi ? std::pair<size_t,size_t>{lo,hi} : std::pair<size_t,size_t>{0,0};
    }
    if( f.col != 0 ){ return {0,n}; }
    qtl::op o = f.o;
    if( f.flip ){ switch( o ){ case qtl::op::less: o=qtl::op::greater; break; case qtl::op::less_equal: o=qtl::op::greater_equal; break;
                             case qtl::op::greater: o=qtl::op::less; break; case qtl::op::greater_equal: o=qtl::op::less_equal; break; default: break; } }
    switch( o ){
    case qtl::op::equal_to: return {lower(f.v), upper(f.v)};
    case qtl::op::less: return {0, lower(f.v)};
    case qtl::op::less_equal: return {0, upper(f.v)};
    case qtl::op::greater: return {upper(f.v), n};
    case qtl::op::greater_equal: return {lower(f.v), n};
    default: return {0,n};
    }
  }
  // True when fast_range0's stretch is exactly the rows that satisfy f, apart from rows whose column 0 is missing or null: a single
  // comparison on column 0 other than !=, or an AND of such. (An OR takes the hull, and != or another column leaves the stretch open.)
  static bool fast_exact0(const fastpred &f){
    if( f.kind == 1 ){ for( const auto &s:f.sub ){ if( !fast_exact0(s) ){ return false; } } return !f.sub.empty(); }
    if( f.kind != 0 || f.col != 0 ){ return false; }
    switch( f.o ){
    case qtl::op::equal_to: case qtl::op::less: case qtl::op::less_equal: case qtl::op::greater: case qtl::op::greater_equal: return true;
    default: return false;
    }
  }
  // Fast vertex test (speed3). search_vertex tested every child against the range form of the query with the general interval
  // evaluator; that was most of the time in a sorted-leaf search (pooled profile: optree::eval 43%). When the query compiles to
  // a fastpred (see fast_compile), a child is pruned when the fastpred cannot hold anywhere in the child's path: a comparison
  // on column c cannot hold if c's interval lies wholly on the wrong side of the literal (strictly; a literal on a bound is
  // left to the leaf's row tests), AND fails if any part fails, OR if all do. Infinite, empty and null bounds never prune.
  // This prunes no more than the general test can justify; the rows are still tested one by one in search_leaf.
  // fast_vertices: 0 off, 1 on, 2 on and checked against the general test (counts in vx_*).
  static inline int fast_vertices = 1;
  static inline long vx_fast = 0, vx_fast_pruned = 0, vx_general = 0, vx_only_fast = 0, vx_only_general = 0;
  static bool fast_admit(const fastpred &f, const path &p, size_t d = (size_t)-1, const qtl::interval *sd = nullptr){
    if( f.kind == 1 ){ for( const auto &s:f.sub ){ if( !fast_admit(s, p, d, sd) ){ return false; } } return true; }
    if( f.kind == 2 ){ for( const auto &s:f.sub ){ if( fast_admit(s, p, d, sd) ){ return true; } } return false; }
    const qtl::interval *iv = f.col == d && sd ? sd : f.col < p.size() ? &p[f.col] : nullptr;
    if( !iv ){ return true; }
    const auto &lo = iv->l().value(), &hi = iv->u().value();
    auto usable = [](const lex::scalar &x){ return !x.is_null() && !x.is_inf(); };
    auto cmpv = [&](const lex::scalar &x){ int c = static_cast<const lex::number&>(x).cmp(f.v); return (c > 0) - (c < 0); };
    qtl::op o = f.o;
    if( f.flip ){ switch( o ){ case qtl::op::less: o=qtl::op::greater; break; case qtl::op::less_equal: o=qtl::op::greater_equal; break;
                             case qtl::op::greater: o=qtl::op::less; break; case qtl::op::greater_equal: o=qtl::op::less_equal; break; default: break; } }
    switch( o ){
    case qtl::op::equal_to: return !( (usable(lo) && cmpv(lo) > 0) || (usable(hi) && cmpv(hi) < 0) );
    case qtl::op::less: case qtl::op::less_equal: return !( usable(lo) && cmpv(lo) > 0 );
    case qtl::op::greater: case qtl::op::greater_equal: return !( usable(hi) && cmpv(hi) < 0 );
    default: return true;
    }
  }
  // Seek (speed4). The children of a vertex split on column d are in order on d (the cut points are a std::set). fast_hull
  // gives the bounds a fastpred puts on column d: a comparison on d bounds it, AND takes the tighter bounds, OR the looser
  // (a part with no bound leaves that side open). Children wholly below lo (their upper cut < lo) are skipped with
  // lower_bound on the cut points, and the loop stops at the first child wholly above hi (its lower cut > hi). Every child
  // skipped this way is one fast_admit would prune. fast_seek: 0 off, 1 on; with fast_vertices == 2 nothing is skipped, and
  // each child that would be is tested with fast_admit instead (vx_seek_skipped; vx_seek_wrong counts any it would keep).
  static inline int fast_seek = 1;
  static inline long vx_seek_skipped = 0, vx_seek_wrong = 0;
  struct fast_hull_t{ std::optional<lex::scalar> lo, hi; };
  static int cmp_scalar(const lex::scalar &a, const lex::scalar &b){ int c = static_cast<const lex::number&>(a).cmp(b); return (c > 0) - (c < 0); }
  static bool usable_bound(const lex::scalar &x){ return !x.is_null() && !x.is_inf(); }
  static fast_hull_t fast_hull(const fastpred &f, size_t d){
    fast_hull_t r;
    if( f.kind == 1 ){
      for( const auto &s:f.sub ){
        auto h = fast_hull(s, d);
        if( h.lo && (!r.lo || cmp_scalar(*h.lo, *r.lo) > 0) ){ r.lo = h.lo; }
        if( h.hi && (!r.hi || cmp_scalar(*h.hi, *r.hi) < 0) ){ r.hi = h.hi; }
      }
      return r;
    }
    if( f.kind == 2 ){
      bool first = true;
      for( const auto &s:f.sub ){
        auto h = fast_hull(s, d);
        if( first ){ r = h; first = false; continue; }
        r.lo = (r.lo && h.lo) ? (cmp_scalar(*h.lo, *r.lo) < 0 ? h.lo : r.lo) : std::nullopt;
        r.hi = (r.hi && h.hi) ? (cmp_scalar(*h.hi, *r.hi) > 0 ? h.hi : r.hi) : std::nullopt;
      }
      return r;
    }
    if( f.col != d || !usable_bound(f.v) ){ return r; }
    qtl::op o = f.o;
    if( f.flip ){ switch( o ){ case qtl::op::less: o=qtl::op::greater; break; case qtl::op::less_equal: o=qtl::op::greater_equal; break;
                             case qtl::op::greater: o=qtl::op::less; break; case qtl::op::greater_equal: o=qtl::op::less_equal; break; default: break; } }
    switch( o ){
    case qtl::op::equal_to: r.lo = f.v; r.hi = f.v; break;
    case qtl::op::less: case qtl::op::less_equal: r.hi = f.v; break;
    case qtl::op::greater: case qtl::op::greater_equal: r.lo = f.v; break;
    default: break;
    }
    return r;
  }
  static const fastpred *vertex_fastpred(const qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> &e, dedup_state *ds){
    if( !fast_vertices || !ds ){ return nullptr; }
    if( !ds->fp_tried ){
      ds->fp_tried = true;
      if( e.has_value() ){ auto f = std::make_shared<fastpred>(); if( fast_compile(e.value(), *f) ){ ds->fp = f; } }
    }
    return ds->fp.get();
  }
  static recursive_generator<qtl::row> search_leaf(const lattice &l, path p, const qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>> &e, dedup_state *ds=nullptr, qtl::counted_ptr<vertex> v={}){
    TRACE(std::cerr << __PRETTY_FUNCTION__ << "(" << p << ") " << __LINE__ << '\n'; )
      if( !v ){ v = (*(l.m))[p]; }
      // By reference (speed branch): copying the whole leaf for every search cost as much as testing it. `v` holds the vertex
      // for the life of this frame; the leaf must not be changed while a query is reading it (split_leaf below runs after the loop).
      if( ds ){ if( !ds->leaves.insert((const void*)&*v).second ){ co_return; } ds->keep.push_back(v); }
      const auto &r = v->log();
      std::unordered_multimap<size_t,size_t> here; // unsorted leaf: rows of this leaf already returned, hash -> index in r
      sample<row> pass, fail;
      // speed5: the fast predicate is compiled once per search and kept in dedup_state, not compiled again for every leaf.
      fastpred own; const fastpred *fpp = nullptr;
      if( fast_rows && e.has_value() ){
        if( ds ){ if( !ds->fp_tried ){ ds->fp_tried = true; auto f = std::make_shared<fastpred>(); if( fast_compile(e.value(), *f) ){ ds->fp = f; } } fpp = ds->fp.get(); }
        else if( fast_compile(e.value(), own) ){ fpp = &own; }
      }
      const bool fast = fpp != nullptr; const fastpred &fp = fast ? *fpp : own;
      // The stretches of the leaf to read. Unsorted: all of it. Sorted (sort_leaves()): with a fast predicate, the stretch where column 0
      // can satisfy it, found by two binary searches; otherwise the leaf is halved and stretches whose column-0 range the query rules
      // out are skipped. Pinned columns are left out of stored rows, so a leaf under a pinned path is read whole.
      std::vector<std::pair<size_t,size_t>> spans;
      bool pinned=false; for( const auto &x : p ){ if( x.is_point() ){ pinned=true; } }
      const bool sorted_read = sorted_leaves && !pinned;
      if( !sorted_read ){ spans.push_back({0,r.size()}); }
      else if( fast ){
        auto sp = fast_range0(fp, r); spans.push_back(sp);
        if( fast_rows == 2 ){ for( size_t k=0; k<r.size(); ++k ){ if( (k<sp.first || k>=sp.second) && (path(),r[k]).satisfies(e) == kleen::T ){ ++fast_mismatch; } } }
      }else{
        const auto re = e.range_form();
        std::vector<std::pair<size_t,size_t>> todo{{0,r.size()}};
        while( !todo.empty() ){
          auto [a,b] = todo.back(); todo.pop_back();
          if( b-a > 16 && r[a].size() && r[b-1].size() ){
            auto I = qtl::interval(lex::scalar(r[a][0]), qtl::infi, lex::scalar(r[b-1][0]), qtl::supre);
            if( re.admits(path() + segment(0, I)) == kleen::F ){ continue; }
            size_t m = a + (b-a)/2; todo.push_back({m,b}); todo.push_back({a,m}); continue;
          }
          if( !spans.empty() && spans.back().second == a ){ spans.back().second = b; } else { spans.push_back({a,b}); }
        }
      }
      size_t last = (size_t)-1; // sorted leaf: the row last returned (equal rows are next to each other)
      const bool exact = sorted_read && fast && leaf_exact && fast_exact0(fp); // speed5: rows in the stretch need no test
      for( auto [sa,sb] : spans ) for( size_t idx=sa; idx<sb; ++idx ){
        const auto &i = r[idx];
	TRACE(std::cerr << "i = " << i << "\n"; );
	//	TRACE(std::cerr << "path(),i) = " << (path(),i) << "\n"; );
	++traversal_stats::leaf_rows_evaluated;
	kleen k;
	std::optional<bool> fr;
	if( exact && i.size() && !i[0].is_null() ){
	  fr = true; ++leaf_exact_rows;
	  if( fast_rows == 2 && (path(),i).satisfies(e) != kleen::T ){ ++fast_mismatch; fr.reset(); }
	}else if( fast ){ fr = fast_eval(fp, i); }
	if( fr ){
	  ++fast_used; k = *fr ? kleen::T : kleen::F;
	  if( fast_rows == 2 && (path(),i).satisfies(e) != k ){ ++fast_mismatch; k = (path(),i).satisfies(e); }
	}else{
	  if( fast ){ ++fast_fallback; }
	  k = (path(),i).satisfies(e);
	}
	if( k == kleen::T ){
	  ++traversal_stats::rows_yielded;
	  if( !sorted_read ){ pass.push_back(i); } // speed5: the samples only feed split_leaf, which a sorted read skips
	  TRACE( std::cerr<< "co_yield i\n"; )
	  bool dup=false;
	  if( ds ){
	    if( ds->dag ){ dup = !ds->seen.insert(lex::string::_string((lex::string)row(i))).second; }
	    else if( sorted_read ){ dup = last != (size_t)-1 && r[last]==i; if( !dup ){ last=idx; } }
	    else{ size_t h=row_hash(i); auto [a,b]=here.equal_range(h); for( ; a!=b && !dup; ++a ){ dup = r[a->second]==i; } if( !dup ){ here.emplace(h,idx); } }
	  }
	  // The stored row itself is yielded, not a copy: the generator passes a pointer, and the caller copies only if it wants to.
	  // The caller must not change it, and it is valid until the search goes on to the next row.
	  if( !dup ){ co_yield const_cast<row&>(i); }
	}else{
	  if( !sorted_read ){ fail.push_back(i); }
	  TRACE(std::cerr << "fail(" << i << ")" << '\n';)
        }
      }
      if( sorted_read ){ co_return; } // no split: with binary search a leaf needs none
      // Phase2 C2b.2b: on leaf exhaustion, teach the store where to split
      // (mirrors upstream operator++'s trigger, upstream:2185-2189) -- fires
      // once per full leaf traversal here (the coroutine iterates a leaf to
      // completion in one call, unlike the old engine's per-++ resumption).
      split_leaf(l, p, e, pass, fail);
    TRACE( std::cerr << __FUNCTION__ << " co_return;\n"; )
      co_return;
  }
  // Span search (span branch). The iterator's chain (dedup_search -> search_vertex -> search_leaf) hands every row up through a
  // coroutine resume at each level; on the 100,000-record test that was about 55% of the time. span_search walks the same vertices
  // with the same pruning and seek as plain recursive calls, and gives the caller each sorted leaf's matching rows as stretches of
  // consecutive rows in the leaf: fn(const row *first, size_t n). A leaf it cannot read that way (unsorted or under a pinned path,
  // a query with no fast predicate, a DAG, fast_rows checking, a prefix) goes through search_leaf, one row at a time as fn(&row, 1).
  // The rows and their order are the iterator's. The rows are the stored ones: valid until the store is changed.
  static inline int span_reads = 1; // 0: every leaf through search_leaf
  static inline long span_leaves = 0, span_fallback_leaves = 0;
  using span_expr = qtl::optexpr<qtl::basic_interval<lex::scalar, void>, qtl::intvec<>>;
  template<class F> static void span_search(const lattice &l, const span_expr &e, const row &prefix, F &fn){
    dedup_state ds; const auto re = e.range_form();
    span_vertex(l, path(), e, re, ds, prefix, fn);
  }
  template<class F, class RE> static void span_vertex(const lattice &l, const path &p, const span_expr &e, const RE &re, dedup_state &ds, const row &prefix, F &fn){
    ++traversal_stats::vertices_visited;
    auto at=(*(l.m)).find(p);
    if( at==(*(l.m)).end() || !at->second ){ return; }
    auto v=at->second;
    if( v->is_leaf() ){ span_leaf(l, p, e, ds, v, prefix, fn); return; }
    if( !ds.dag ){ size_t n=0; for( const auto &s:v->divs() ){ n += !s.div().empty(); } if( n>1 ){ ds.dag=true; } }
    auto d=choose(v->divs());
    const fastpred *fp = vertex_fastpred(e, &ds);
    const splits &sp = v->divs()[d];
    auto it = sp.begin();
    fast_hull_t h; if( fp && fast_seek ){ h = fast_hull(*fp, d); }
    size_t below = 0;
    if( h.lo ){
      auto lb = sp.div().lower_bound(boundary_t(*h.lo, qtl::sign(qtl::sign::minus)));
      if( fast_vertices == 2 ){ below = std::distance(sp.div().begin(), lb); }
      else if( lb != sp.div().begin() ){ it = splits::iterator(&sp, std::prev(lb), false); }
    }
    for( size_t k = 0; it != sp.end(); ++it, ++k ){
      auto s = *it;
      const bool above = h.hi && usable_bound(s.l().value()) && cmp_scalar(s.l().value(), *h.hi) > 0;
      if( above && fast_vertices != 2 ){ break; }
      if( above || k < below ){ ++vx_seek_skipped; if( fast_admit(*fp, p, d, &s) ){ ++vx_seek_wrong; } continue; }
      if( fp ){
        ++vx_fast;
        const bool pruned = !fast_admit(*fp, p, d, &s);
        if( fast_vertices == 2 ){ const bool g = re.admits(p+segment(d,s)) == kleen::F; if( pruned && !g ){ ++vx_only_fast; } if( !pruned && g ){ ++vx_only_general; } }
        if( pruned ){ ++vx_fast_pruned; ++traversal_stats::vertices_pruned; continue; }
      }
      auto p2 = p+segment(d,s);
      if( !fp ){ ++vx_general; if( re.admits(p2) == kleen::F ){ ++traversal_stats::vertices_pruned; continue; } }
      span_vertex(l, p2, e, re, ds, prefix, fn);
    }
  }
  template<class F> static void span_leaf(const lattice &l, const path &p, const span_expr &e, dedup_state &ds, qtl::counted_ptr<vertex> v, const row &prefix, F &fn){
    bool pinned=false; for( const auto &x : p ){ if( x.is_point() ){ pinned=true; } }
    const fastpred *fp = nullptr;
    if( span_reads && sorted_leaves && !pinned && fast_rows == 1 && !ds.dag && prefix.empty() && e.has_value() ){
      if( !ds.fp_tried ){ ds.fp_tried = true; auto f = std::make_shared<fastpred>(); if( fast_compile(e.value(), *f) ){ ds.fp = f; } }
      fp = ds.fp.get();
    }
    if( !fp ){ // one row at a time, as the iterator does
      ++span_fallback_leaves;
      for( auto &r : search_leaf(l, p, e, &ds, v) ){
        if( r.size() < prefix.size() || !std::equal(prefix.begin(), prefix.end(), r.begin()) ){ continue; }
        fn((const row*)&r, (size_t)1);
      }
      return;
    }
    if( !ds.leaves.insert((const void*)&*v).second ){ return; }
    ds.keep.push_back(v); ++span_leaves;
    const auto &r = v->log();
    auto [sa,sb] = fast_range0(*fp, r);
    const bool exact = leaf_exact && fast_exact0(*fp);
    const row *base = r.data();
    size_t run = sa, last = (size_t)-1; // run: where the current stretch began; last: the row last returned (equal rows are adjacent)
    auto flush = [&](size_t end){ if( end > run ){ traversal_stats::rows_yielded += end-run; fn(base+run, end-run); } };
    for( size_t idx=sa; idx<sb; ++idx ){
      const auto &i = r[idx];
      bool ok;
      if( exact && i.size() && !i[0].is_null() ){ ok = true; ++leaf_exact_rows; ++fast_used; }
      else{ auto fr = fast_eval(*fp, i); if( fr ){ ++fast_used; ok = *fr; }else{ ++fast_fallback; ok = (path(),i).satisfies(e) == kleen::T; } }
      if( ok && last != (size_t)-1 && r[last]==i ){ ok = false; } // a duplicate of the row before it
      if( ok ){ last = idx; }else{ flush(idx); run = idx+1; }
    }
    flush(sb);
    traversal_stats::leaf_rows_evaluated += sb > sa ? sb-sa : 0;
  }
}; // end class store
    //using expr=store::expr;
// using optexpr=store::optexpr;
  //

  
}; // end namespace qtl
#ifndef NDEBUG
/// Explicitly instantiate any STL stuff you need in order to debug
template class std::vector<qtl::store::lattice::kve::iterator>; // stack
template class std::vector<lex::scalar>; // row
//__attribute__(used)
#endif

#if __INCLUDE_LEVEL__ + !defined __INCLUDE_LEVEL__ < 1 + defined TEST_H
namespace qtl{
#define BASE_T std::vector<row>
 class model:public BASE_T{
 public:
  using base_t=BASE_T;
#undef BASE_T
  using base_t::base_t;
  static inline base_t base;
  using requirements=path::requirements;
#define BASE_T std::tuple<model::base_t*,requirements>
  class lval:public BASE_T{
     public:
     using base_t=BASE_T;
    #undef BASE_T
     auto& predicate(){ return std::get<1>(*(base_t*)this); }
     auto& base(){ return std::get<0>(*(base_t*)this); }
     auto& cont(){ return std::get<0>(*(base_t*)this); }

     lval(const requirements &p):base_t(&model::base,p){}
     lval(const row  &p):base_t(&model::base,{p,{}}){}
     lval(const expr &p):base_t(&model::base,{(std::vector<lex::scalar>){},p}){}
     auto operator[](const store::optexpr &e){
       auto ret=*this;
       if( e && predicate().expr() ){
         ret.predicate().expr()=/* predicate().expr().value() & */e.value();
       }
     }
     auto operator[](const row &r){
       auto ret=*this;
       ret.predicate().prefix() =  ret.predicate().prefix() + r;
     }
     auto begin(){
       return iterator(this/*,model::base.begin()*/);
     }
     auto end(){
       return iterator(nullptr);
     }
#define BASE_T std::tuple<lval*,model::base_t::iterator>
     class iterator:public BASE_T{
     public:
      using base_t=BASE_T;
       using base_t::base_t;
      #undef BASE_T
       auto& it(){ return std::get<1>(*(base_t*)this); }
       auto it()const{ return  std::get<1>(*(base_t*)this); }
       auto r()const{ return  std::get<0>(*(base_t*)this); }
       auto& r(){ return  std::get<0>(*(base_t*)this); }
       auto end()const{ return model::base.end(); }
       auto operator*()const{
	 return *it();
       }
       bool satisfy(){
         NOTRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	   if( r()->predicate().expr().has_value() && r()->predicate().expr().value().cachevalue.has_value() ){
	     NOTRACE( std::cerr << r()->predicate().expr().value() << '\n'; );
          }
         while( it() != end()  && !r()->predicate().admits(*it()) ){
           ++it();
         }
	 if( it() != end() ){
	   NOTRACE( std::cerr << *it() << " satisfies\n"; )
	 }else{
      	   NOTRACE( std::cerr << "satisfy:end()\n"; )
	 }
	 return it() != end();
       }
       auto operator++(){
         ++it();
    	 satisfy();
       }
       auto operator!=(nullptr_t n)const{
         TRACE( std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n"; )
	 return it()!=end();
       }
       auto operator!=(const iterator &e)const{
         TRACE( std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n"; )
	 return it()!=e.it();
       }
       auto operator!=(const model::base_t::iterator &e)const{
         TRACE( std::cerr << __PRETTY_FUNCTION__ << ":" << __LINE__ << "\n"; )
	 return it()!=e;
       }
       template<typename T>
       auto operator==(const T& t)const{
	 return !(*this!=t);
       }
       iterator(lval*l):base_t(l,l->cont()->begin()){
	 satisfy();
       }
    }; // end class model::lval::iterator
     void operator=(const row &r){
       cont()->push_back(predicate().prefix()+r);
     }
     void operator=(nullptr_t n){
       for( auto p=cont()->begin(); p != cont()->end(); ){
	 if( predicate().admits(*p) ){
           p=cont()->erase(p);
         }else{
	   ++p;
         }
       }
     }
     lval operator[]( const expr &t ){
       lval ret=*this;
       store::conjoin(ret.predicate().expr(), t);
       return ret;
     }
  }; // end class model::lval
  lval operator[]( const requirements &r ){
    return lval(r);
  }
 }; // end class model
  class test{
  public:
    model m;
    store s;
    class lval{
  public:
      model::lval m;
      store::lval s;
      class iterator{
      public:
        model::lval::iterator m;  
        store::lval::iterator s;  
        std::set<row>srows;
        std::set<row>mrows;
        iterator(const model::lval::iterator &m, store::lval::iterator s):m(m),s(std::move(s)){}
        //iterator(nullptr_t n):m(n),s(n){}
        auto operator*(){ 
	 assert( s!=s.end() );
	 NOTRACE( std::cerr << "*s=" << *s; );
	 assert( m!=m.end() );
         return *m;
        }
        auto operator++(){
	  /*NO*/TRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	    assert( m!=m.end() );
	    assert( s!=s.end() );
	  NOTRACE( std::cerr << "*m=" << *m << '\n'; )
	  NOTRACE( std::cerr << "*s=" << *s << '\n'; )
	    /**/assert( srows.size()==mrows.size() );
  	  srows.insert(*s); mrows.insert(*m);
	  assert( srows.size()==mrows.size() );
          ++s; ++m; 
 	  NOTRACE( std::cerr << (m.it()!=m.end()) << "," << (s.it()!=s.end()) << "," << std::distance(m.it(),m.end()) << '\n'; ) 
 	  NOTRACE( std::cerr << (m!=m.end()) << "," << (s!=s.end()) << "," << std::distance(m.it(),m.end()) << '\n'; ) 
	  if( m!=m.end() && !(s!=s.end()) ){ WARN( qtl::warn() << "*++m=" << *m << "\n"; ); }
	  if( s!=s.end() && !(m!=m.end()) ){ WARN( qtl::warn() << "*++s=" << *s << "\n"; ); }
          return m;
        } 
        auto operator!=(const iterator&e){
	  /*NO*/TRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	    NOTRACE( std::cerr << std::distance(m.it(),e.m.it()) << '\n'; )
	    NOTRACE( std::cerr << std::distance(m.it(),m.end()) <<  '\n'; )
	  if( !(m!=e.m && s!=e.s) ){
            if( srows!=mrows ){
	      WARN( qtl::warn() << srows << " != " << mrows << "\n"; );
            }
	    assert( srows==mrows );
            if( !(m!=m.end()) ){
                    if( s!=s.end() ){
		      WARN( qtl::warn() << "m==m.end() but *s=" << *s << "\n"; );
                       assert(!(s!=s.end()));
                      }

               mrows.clear();
            }
	    if( !(s!=s.end()) ){
                 if( m!=m.end() ){
		   WARN( qtl::warn() << "s==s.end() but *m=" << *m << "\n"; );
		   TRACE( std::cerr << "srows = " << srows << "\n" << "mrows = " << mrows << "\n"; )
                       assert(!(m!=m.end()));
                  } 
                  srows.clear();
               }
	  }
	  NOTRACE( std::cerr << (s!=e.s) << ", " << (s!=s.end()) << '\n' );
	  NOTRACE( std::cerr << "=" << (m!=e.m) << '\n' );
          return m!=e.m;
        }
        auto operator!=(nullptr_t){
	  /*NO*/TRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	  NOTRACE( std::cerr << std::distance(m.it(),m.end()) <<  std::boolalpha << (s.it()!=s.end()) << '\n'; )
	    TRACE( std::cerr << __LINE__ << " " <<  s->m_promise << "\n"; )
	  if( !(m/*.it()*/!=m.end() && s/*.it()*/!=s.end()) ){
	    TRACE( std::cerr << __LINE__ << " " <<  s->m_promise << "\n"; )
            if( srows!=mrows ){
	      TRACE( std::cerr << srows << " != " << mrows << "\n"; )
            }
            if( !(m!=m.end()) ){
	    TRACE( std::cerr << __LINE__ << " " <<  s->m_promise << "\n"; )
                    if( s!=s.end() ){
	    TRACE( std::cerr << __LINE__ << " " <<  s->m_promise << "\n"; )
		      TRACE( std::cerr << "m==m.end() but *s=" << *s << "\n"; )
   		      TRACE( std::cerr << "mrows=" << mrows << "\n"; )
   		      TRACE( std::cerr << "srows=" << srows << "\n"; )
                       assert(!(s!=s.end()));
                      } 
               mrows.clear();
	    }else if( !(s!=s.end()) ){
                 if( m!=m.end() ){
		   /*TRACE*/( std::cerr << "s==s.end() but *m=" << *m << "\n" );
		   /*  TRACE*/( std::cerr << "mrows=" << mrows << "\n" );
   		   /*   TRACE*/( std::cerr << "srows=" << srows << "\n" );
                   /*TRACE*/(std::cerr << "store::root=="<< store::root << '\n');
                       assert(!(m!=m.end()));
                  } 
                  srows.clear();
	    }else{
	      assert( srows==mrows );
            }
	  }
	  NOTRACE( std::cerr << "=" << (m/*.it()*/!=m.end()) << '\n' );
          return m/*.it()*/!=m.end();
	}
      }; // end class test::lval::iterator
      auto begin(){
      TRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	return iterator(m.begin(),s.begin());
      }
      auto   end(){ return nullptr; }
      template<typename T>
       lval(const T&t):m(t),s(t){}
       auto operator=(const row &r){
	  /*NO*/TRACE( std::cerr << __PRETTY_FUNCTION__ << '\n'; )
	 m=r;
	 s=r;
	 return *this;
       }
       lval operator[](const expr &t){
	 TRACE( std::cerr << __PRETTY_FUNCTION__ << "(" << t << ")" << '\n'; )
	 lval ret=*this;
	 ret.m=ret.m[t];
      	 store::conjoin(ret.s.predicate.expr(), t);
         TRACE( std::cerr << "ret.s.predicate=" << ret.s.predicate << "\n"; )
	 return ret;
       }
    }; // end class test::lval
     template<typename T> 
       lval operator[](T t){ return lval(t); }
     lval operator[](const row &t){ return lval(t); }
     lval operator[](const expr &t){ return lval(t); }
     lval operator[](const path::requirements &t){ return lval(t); }

    inline std::ostream &write(std::ostream &os=std::cout, int indent = 0)const{ 
      os << "{model=" << m.base << ",\nstore=" << s << "\n}"; 
      return os;
    }
    void clear(){
      m.base.clear();
      s.clear();
    }
  }; // end class test
  std::ostream &operator<<(std::ostream &os, const test &o){
    o.write(os);
    return os;
  }

}; // end namespace qtl
qtl::test pl;

std::stringstream fss;

#include "randstream.h"
qtl::randstream rnd(
#ifdef FUZZING
		    fss
#else
		    fss
		    //		    std::cin
#endif
		    );
//qtl::randstream rnd;

lex::string rndletter(const std::string &l/*="etaoinshrdlcumwfgypbvkjxqz "*/){
 TRACE( std::cerr << __PRETTY_FUNCTION__  << '\n'; )      
  lex::string ret;
  ret += l[std::min(rnd(0,l.size()-1),rnd(0,l.size()-1))];
 TRACE( std::cerr << __FUNCTION__ << "=" << ret << '\n'; )      
  return ret;
}

char rndletter(const std::vector<std::tuple<char,double>>&v={
  {'j', 0}, // 1856837400
  {'q', 0.000658531709342035}, // 2645182452
  {'z', 0.00159665182779566}, // 2869381994
  {'x', 0.00261428483608388}, // 8033735169
  {'k', 0.00546346772804997}, // 15871199801
  {'w', 0.0110922257088303}, // 18823068302
  {'b', 0.0177678707297557}, // 19927128290
  {'v', 0.0248350731972909}, // 31403271727
  {'p', 0.0359723166679975}, // 43988161156
  {'y', 0.0515728204907197}, // 53654593742
  {'g', 0.0706015471476535}, // 54403556552
  {'f', 0.0898958952098342}, // 55683243089
  {'m', 0.109644087083343}, // 61046421702
  {'c', 0.131294342745273}, // 80192822158
  {'u', 0.159734913929734}, // 88471612094
  {'d', 0.191111577250123}, // 112406534620
  {'l', 0.230976816599849}, // 127031390303
  {'h', 0.276028795085596}, // 148835849712
  {'s', 0.328813775893403}, // 182348473613
  {'a', 0.393484086834081}, // 199634202053
  {'r', 0.464284821632451}, // 202746627058
  {'t', 0.53618938520912}, // 211685951157
  {'i', 0.611264300901314}, // 215475320731
  {'o', 0.68768312534012}, // 215513933277
  {'n', 0.764115643808311}, // 240780091585
  {'e', 0.849508864176989}, // 424334265762
  {'_', 1}, // 721541698508
 }){
  //TRACE(
  //  std::cerr << __PRETTY_FUNCTION__  << '\n';
  //)
  return std::get<0>(v[ rnd( (std::function<double(int)>) [&v](int i){ return std::get<1>(v[i]); },0,(int)v.size()-1) ]);
}
  static const  std::vector<std::tuple<char,double>>firstletter={
  {'x', 0}, // 197814014
  {'z', 0.000274154653028423}, // 310614372
  {'q', 0.000704641723480882}, // 1618537734
  {'k', 0.00294780762414442}, // 3329551342
  {'j', 0.00756230370785633}, // 3699092905
  {'y', 0.012688955310458}, // 5597531872
  {'v', 0.0204466938910204}, // 6021346133
  {'u', 0.0287918056779773}, // 8756866813
  {'g', 0.0409281338085724}, // 12144016371
  {'n', 0.0577587846165732}, // 16865281870
  {'l', 0.0811327377850096}, // 17849942291
  {'e', 0.105871352792167}, // 20666094536
  {'r', 0.134512933145365}, // 20923663849
  {'d', 0.163511484292535}, // 23443194288
  {'m', 0.196001906310384}, // 28321763080
  {'f', 0.235253640671078}, // 29853272312
  {'h', 0.276627926278868}, // 31166010615
  {'p', 0.3198215638461}, // 32017544261
  {'b', 0.364195360020605}, // 32739156230
  {'c', 0.409569253584481}, // 38719371814
  {'w', 0.463231255231875}, // 40841702982
  {'s', 0.519834640824769}, // 49164447263
  {'i', 0.587972694889644}, // 50371493120
  {'o', 0.657783619503091}, // 56635008916
  {'a', 0.736275283994706}, // 71583139170
  {'t', 0.835483880418196}, // 118705240355
    //  {'*', 1}, // 721541698508
  };
  static const  std::vector<std::tuple<char,double>>aftervowel={
  {'j', 0}, // 702148282
  {'h', 0.000519554901361867}, // 1818119757
  {'q', 0.00186487334082534}, // 2032787446
  {'z', 0.00336903522239805}, // 2428152560
  {'k', 0.00516574767779129}, // 6569807805
  {'x', 0.0100270795838817}, // 7822482438
  {'y', 0.0158153285843685}, // 11337207914
  {'w', 0.0242043001028907}, // 14326768892
  {'b', 0.0348053984596582}, // 15246312147
  {'i', 0.0460869132147805}, // 20061499829
  {'g', 0.060931428016039}, // 22589847566
  {'p', 0.077646794733881}, // 23221457180
  {'v', 0.0948295212375595}, // 26182493335
  {'e', 0.114203267625326}, // 27090173912
  {'u', 0.134248652618128}, // 29278739085
  {'o', 0.155913467283739}, // 31946059253
  {'a', 0.17955196657169}, // 33020986674
  {'f', 0.203985858833612}, // 46064930414
  {'m', 0.238071622469343}, // 46832599605
  {'c', 0.272725423229188}, // 55767848946
  {'d', 0.313990865303292}, // 59732713813
  {'l', 0.358190110717368}, // 77839834065
  {'t', 0.415787726985074}, // 109117254393
  {'s', 0.496529082901449}, // 115130853334
  {'r', 0.581720203753118}, // 148247229494
  {' ', 0.691415800354927}, // 190766841729
  {'n', 0.832573800991643}, // 226266786604
    //  {'*', 1}, // 1351441936472
  };
  static const  std::vector<std::tuple<char,double>>afterconsonant={
  {'x', 0}, // 211252731
  {'z', 9.64728913117558e-05}, // 441229434
  {'q', 0.000297969359680866}, // 612395006
  {'j', 0.000577632096224139}, // 1154689118
  {'w', 0.00110494455865891}, // 4496299410
  {'b', 0.0031582718800749}, // 4680816143
  {'v', 0.00529586255109894}, // 5220778392
  {'k', 0.00768003805496109}, // 9301391996
  {'f', 0.011927709433364}, // 9618312675
  {'m', 0.0163201091382358}, // 14213822097
  {'n', 0.0228111424507874}, // 14513304981
  {'p', 0.0294389407631623}, // 20766703976
  {'c', 0.0389224819514656}, // 24424973212
  {'g', 0.0500766467985644}, // 31813708986
  {'y', 0.0646050293416057}, // 42317385828
  {'l', 0.083930131290618}, // 49191556238
  {'d', 0.106394464111029}, // 52673820807
  {'r', 0.130449044450104}, // 54499397564
  {'u', 0.155337311848399}, // 59192873009
  {'s', 0.182368951047552}, // 67217620279
  {'t', 0.213065255633602}, // 102568696764
  {'h', 0.259905354164218}, // 147017729955
  {'a', 0.327044015121221}, // 166613215379
  {'o', 0.403131356299122}, // 183567874024
  {'i', 0.486961389999597}, // 195413820902
  {'e', 0.576201118240997}, // 397244091850
  {' ', 0.757610778205498}, // 530774856779
    //  {'*', 1}, // 2189762617535
  };

lex::string rndstring(int w=2){
  // TRACE(
  std::cerr << __FUNCTION__  << "(" << w << ")" << '\n';
  //)      
  lex::string ret;
  char c=' ';
 constexpr double l=4;
  double p=exp(-l);
  double s=p;
  //  double u=rnd(0,262143)/262144.0;
  int i=1;
  while( rnd(0.9/i) && !rnd.eof() ){
    ++i;
    std::cerr << "rnd(" << 0.9/i << ")\n"; 
  }
  while( ret.size()<i || (c==' '&&rnd(1.0/ret.size())) ){
  //while( ret.empty()|| s<u ){
  //    s += (p *= l/++i);
    switch( c ){
    case ' ':{
      c=rndletter( firstletter );
    };break;
    case 'a':case 'e':case'i':case'o':case'u':{
      c=rndletter( aftervowel );
    };break;
    default:{
      c=rndletter( afterconsonant );
    };break;
    }
    if( c==' ' && --w<0  ){ break; }
    ret += c;
  }
  //TRACE(
  //  std::cerr << __FUNCTION__ << "=" << ret << '\n';
  //)      
  return ret;
}

qtl::row rndrow(){
  // TRACE(
  //   std::cerr << __PRETTY_FUNCTION__  << '\n';
  //   )      
  qtl::row ret;
  for( auto i=rnd(0,3)+rnd(0,2); i>0; --i ){
    ret.push_back(rndstring(ret.size()));
    //TRACE(
    //  std::cerr << __FUNCTION__ << "=" << ret  << '\n';
    //)      
  }
#if 0
  if( ret.size() > 1  && ret[0].size()>1  ){
    std::string s=ret[0];
   TRACE( std::cerr << "s=" << s  << '\n'; )      
    auto p=std::find(s.begin(),s.end(),' ');
    if( p==s.end() ){ --p; }
     s.erase(p,s.end());
     TRACE( std::cerr << "s=" << s  << '\n'; )      
      ret[0]=s;
     TRACE( std::cerr << "ret=" << ret  << '\n'; )      
  }
#endif
 TRACE( std::cerr << __FUNCTION__ << "=" << ret << '\n'; )      
  return ret;
}
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *Data, size_t Size) {
  int seed=0;
  std::cerr << __FUNCTION__ << '(';
 std::cerr << (void*)Data << "," << Size << ")\n";
 if( Size==0 ){
   return 0;
 }
  if( Size > 4 ){
    seed = *(int *)Data;
    Data +=4;
    Size -=4;
  }
    std::cerr << "seed=" << seed << "\n";
    rnd.seed(seed);
    std::cerr << "Size=" << Size << "\n";

  //  std::mt19937 gen(seed);

  std::cerr <<  "pl.m.base.size()=" <<  pl.m.base.size() << "\n";
  pl.clear();
  std::cerr <<  "pl.m.base.size()=" <<  pl.m.base.size() << "\n";
  std::string s((char *)Data,Size);
  std::cerr << "s.size()=" << s.size() << "\n";
  std::cerr << "s.front()=" << (int)s.front() << "\n";

  //  std::cerr << "fss.eof()=" << fss.eof() << "\n";
  //  std::cerr << "fss.fail()=" << fss.fail() << "\n";
  //  std::cerr << "fss.bad()=" << fss.bad() << "\n";
  //  std::cerr << "fss.tellg()=" << fss.tellg() << "\n";
  //  std::cerr << "fss.eof()=" << fss.eof() << "\n";
  //  std::cerr << "fss.fail()=" << fss.fail() << "\n";
  //  std::cerr << "fss.bad()=" << fss.bad() << "\n";
  fss.str(s);
  //  std::cerr << "fss.eof()=" << fss.eof() << "\n";
  //  std::cerr << "fss.fail()=" << fss.fail() << "\n";
  //  std::cerr << "fss.bad()=" << fss.bad() << "\n";
  //  std::cerr << "fss.clear()" << "\n";
  fss.clear();
  std::cerr << "fss.eof()=" << fss.eof() << "\n";
  std::cerr << "fss.fail()=" << fss.fail() << "\n";
  std::cerr << "fss.bad()=" << fss.bad() << "\n";

  std::cerr << "fss.tellg()=" << fss.tellg() << "\n";
  std::cerr << "fss.peek()=" << (int)fss.peek() << "\n";

pid_t pid = getpid();
  std::string tempname="p." + std::to_string(getpid())+".tmp";
int bs=0;
  

using namespace lex::literals;
#if 0
//    TRACE( std::cout << std::boolalpha << (std::is_same_v<lex::string,lex::interval<lex::string>>) << "\n"; )
{
    auto t=lex::tuple{"AA\0BB"_s,"YY\0ZZ"_s};
    TRACE( std::cout << decltype(t)::depth << "\n"; )
    TRACE( std::cout << "lt:" << qtl::visible(t._this) << "\n" );
    decltype(t)::std_t st=t;
    auto [t0,t1]=st;
    TRACE( std::cout << qtl::visible(t0._this)<< "," << qtl::visible(t1._this) << "\n" );
    auto lv=lex::vector{"c\0d"_s,"c\0d"_s};
    TRACE( std::cout << decltype(lv)::depth << "\n"; )
    TRACE( std::cout << "lv:" << qtl::visible(lv._this) << "\n" );
    auto sv=(decltype(lv)::std_t)lv;
    TRACE( std::cout << sv << "\n" );

    auto b0 = --"c\0d"_s;
    TRACE( std::cout << b0 << "\n" );
    TRACE( std::cout << "b0.value()._this:"<< qtl::visible(b0.value()._this) << "\n" );
    decltype(b0)::lex_t l0=b0;
    TRACE( std::cout << "l0._this" << qtl::visible(l0._this) << "\n" );
 
   auto b1 = "c\0d"_s++;
    TRACE( std::cout << b1 << "\n" );
    TRACE( std::cout << "b1.value()._this:"<<qtl::visible(b1.value()._this) << "\n" );
    decltype(b0)::lex_t l1=b1;
    TRACE( std::cout << "l1._this" << qtl::visible(l1._this) << "\n" );
}


{    
    auto cd_ef = ("cd"_s <= x::x <= "ef"_s);
    TRACE( std::cout << "cd_ef=" << cd_ef << '\n'; )
     lex::interval li=cd_ef;
    TRACE( std::cout << "lex::interval="<<qtl::visible(li._this) << '\n'; )
      qtl::interval qi=li;
    TRACE( std::cout << "qtl::interval="<<(qtl::interval)li << '\n'; )
    NOTRACE( std::cout << qtl::type_name<decltype(cd_ef)>() << '\n'; )
 }
#endif

  std::set<qtl::row> uniq;
  
  std::vector<std::string>ops={"<","<=","=",">=",">","!="};
  const std::deque<long>pos0={0,0,0};
  std::deque<long>pos={0,0,0};
  pos=pos0;
  while( !fss.eof() ){
    auto r=rndrow();
    //TRACE(  std::cerr << " pl.m.base.size()=" <<  pl.m.base.size() << "\n"; )
    TRACE( std::cerr << "r=" << r << '\n'; )
      if( r.size()>1 && !uniq.count(r) ){
	//std::cerr << __LINE__ << "\n";
	  int n=1+(rnd(0,rnd(0,std::max(r.size(),(size_t)2)-2)));
          auto k=qtl::row(r.begin(),r.begin()+n);
          auto v=qtl::row(r.begin()+n,r.end());
          std::cerr << '[' << k <<  "]=" <<  v << '\n';
	  pl[k]=v;      
	  uniq.insert(r);
    }else if( pl.m.base.size() ){
	//	std::cerr << __LINE__ << "\n";
	int o=rnd(0,ops.size()+1);
	int m=rnd(0,pl.m.base.size()-1);
        r=pl.m.base[m];
        TRACE( std::cerr << "m[" << m << "]==" << r << '\n'; )
	if( o>ops.size() ){
	    TRACE( std::cerr << '[' << r <<  "]=nullptr" << '\n'; )
	     //pl[r]=nullptr;      
	    //if( rnd(0,log(pl.m.base.size())) > r.size() ){
	    // int n=rnd(0,r.size()-1); 
	    //  NOTRACE( std::cerr << '[' << "col."<<n << "=" << r[n] <<  "]=nullptr" << '\n'; )
	    //}
	}else if( o==ops.size() ){
	  //std::cerr << __LINE__ << "\n";
	    int n=rnd(1,r.size()-1); 
	    while( ((r[n]=rndstring(n)), uniq.count(r)) ){}
	    //n=1+(rnd(0,rnd(0,std::max(r.size(),(size_t)2)-2)));
          auto k=qtl::row(r.begin(),r.begin()+n);
          auto v=qtl::row(r.begin()+n,r.end());
          std::cerr << '[' << k <<  "]=" <<  v << '\n';
	  pl[k]=v;      
	  uniq.insert(r);
	}else{
	  //std::cerr << __LINE__ << "\n";
    	    int n=rnd(0,r.size()-1); 
            auto k=qtl::row(r.begin(),r.begin()+(n>1?rnd(0,n-1):0));
	    //int o=rnd(0,ops.size()-1);
	    auto op=ops[o];

    	    std::cerr << "pl[" << k << "][ " << "col."<<n << op << r[n] <<  " ]" << '\n';

	    std::ostringstream s;
            s<<n;
	    qtl::expr col=qtl::expr(qtl::op::column,s.str());
	    qtl::expr val=qtl::expr(qtl::op::lit,qtl::interval(r[n]));

	    NOTRACE( std::cerr << col.stringify() << op << val.stringify() << "\n"; )
	      qtl::op cmp=std::vector<qtl::op>{qtl::op::less,qtl::op::less_equal,qtl::op::equal_to,qtl::op::greater_equal,qtl::op::greater,qtl::op::not_equal_to}[o];

	    qtl::expr e(cmp,{col,val});
	    NOTRACE( std::cerr << e.stringify() << "\n"; )
	    NOTRACE( pl.write(); )
	    for( auto r:pl[k][ e ] ){
		std::cerr << r << "\n";
            }
	}
    }
    TRACE( std::cerr << "m.size()=" << pl.m.base.size() << '\n'; )
      if( pl.m.base.size()==10 ){
	;TRACE( std::cerr << "debughook\n"; );
      }
      NOTRACE(  pl.s.write(); )
	if( bs!=pl.m.base.size() && rnd(1.0/sqrt(1.0+pl.m.base.size())) ){
	  bs=pl.m.base.size();
	qtl::store::root.save(tempname);
	qtl::store::root.get(tempname);
      }
      //std::cerr << __LINE__ << '\n';
      //   std::cerr << pos.size() << '\n';
    pos.pop_front();
    //std::cerr << __LINE__ << '\n';
    pos.push_back(rnd.tellg());
    std::cerr << pos.back() << '\n';
    static auto p2=[](long n){ return n & -n; };
    static auto m2=[](long n){ return p2(n)-1; };
    static auto next_power_2=[](long n){
      n -= 1;
      n |= n>>1;
      n |= n>>2;
      n |= n>>4;
      n |= n>>8;
      return n+1;
    };
    //std::cerr << __LINE__ << '\n';
    long m=m2(pos[0])|m2(pos[1])|3;
    //std::cerr << __LINE__ << '\n';
    long s=next_power_2(pos.back()&m)+(pos.back()&~m);
    //std::cerr << __LINE__ << '\n';
    TRACE( qtl::cerr << pos << "->" << s << "=" << std::oct << s << std::dec << '\n'; )

    TRACE( qtl::cerr << m2(pos[0]) << "|" << m2(pos[1]) << "|3 = " << m << '\n'; )
    TRACE( qtl::cerr << "np2(" << (pos.back()&m) << ")+" << (pos.back()&~m) << "\n"; )
    // std::cerr << s << '\n';
    rnd.seekg(s);
    pos.back()=s;
    std::cerr << s<< "," << rnd.tellg() << '\n';
  }
//  TRACE( pl.s.write(); )
//  qtl::store::root.save("s.");

TRACE( std::cerr << pl.m.base.size() << " root:" << qtl::store::root << "\n"; );
  return 0;  // Non-zero return values are reserved for future use.
}


#ifndef FUZZING
int main( int argc, char *argv[] ){ 
std::ifstream in;
 std::streambuf *cinbuf;
if( argc==2 && std::strcmp(argv[1],"dict")==0 ){
  std::cout << "\"@\"\n\"?\"\n";
   exit(0);
   for( auto i='@'; i<='_'; ++i ){ std::cout << '"' <<  i << '"'<< '\n'; }
   exit(0);
 }else if(  argc==2 && std::strcmp(argv[1],"fuzz")==0 ){
  for( auto i='@'; i<='_'; ++i ){ std::cout << i;  }
   std::cout << '\n';
   exit(0);
 }
if( argc==2 ){
  if(std::ifstream is{argv[1], std::ios::binary | std::ios::ate}) {
        auto size = is.tellg();
        std::string str(size, '\0'); // construct string to stream size
        is.seekg(0);
        if( is.read(&str[0], size) ){
	  LLVMFuzzerTestOneInput((uint8_t *)&str[0],size);
	  exit(0);
        }
    }
}

using namespace lex::literals;
#if 0
    auto cd_ef = ("cd"_s < x::x < "ef"_s);
    TRACE( std::cout << "cd_ef=" << cd_ef << '\n'; )
     lex::interval li=cd_ef;
    TRACE( std::cout << "lex::interval="<<qtl::visible(li._this) << '\n'; )
      qtl::interval qi=li;
    TRACE( std::cout << "qtl::interval="<<(qtl::interval)li << '\n'; )
    NOTRACE( std::cout << qtl::type_name<decltype(cd_ef)>() << '\n'; )
//exit(1);
     qtl::store::path p{{"ab"_s},{cd_ef},(1 <= x::x < 2)};
      TRACE( std::cout << qtl::type_name<decltype(p)>() << '\n'; )
    TRACE( std::cout << "p=" << p << '\n'; )
    qtl::store::path::lex_t lp=p;
    TRACE( std::cout << lp << '\n'; )
    qtl::store::path p2=lp;
    TRACE( std::cout << "p2=" << lp << '\n'; )
    assert(!qtl::store::path::lexicographical_less()(p2,p));
    assert(!qtl::store::path::lexicographical_less()(p,p2));
    //    exit(1);
  }
#endif
  std::set<qtl::row> uniq;  
#if 0
  pl[{ "12"_s, "34"_s }] = { "56"_s, "78"_s };
  uniq.insert({"12"_s, "34"_s,"56"_s, "78"_s});
  std::cerr << &pl << "\n";
  pl[{ "12"_s }] = { "56"_s, "78"_s, "12"_s };
  uniq.insert({"12"_s, "56"_s, "78"_s, "12"_s});
  std::cerr << &pl << "\n";
  pl[{ "12"_s, "34"_s, "56"_s }] = {{ "xyz"_s }};
  uniq.insert({"12"_s, "56"_s, "78"_s, "xyz"_s});
  pl[{ "foo"_s }]                = {{ "bar"_s }};
  uniq.insert({"foo"_s,"bar"_s});
  std::cerr << "save:" << qtl::store::root << "\n";
  qtl::store::root.save();
  qtl::store::root.get();
  std::cerr << "get:" << qtl::store::root << "\n";
  qtl::store::root.save("s2");
#else
  {
    static std::vector<qtl::row> data={
      {"A0"_s,"a1"_s,"12"_s},
      {"A0"_s,"a1"_s,"22"_s},
      {"A0"_s,"a1"_s,"32"_s},
      {"A0"_s,"a1"_s,"42"_s},

      {"A0"_s,"b1"_s,"12"_s},
      {"A0"_s,"b1"_s,"22"_s},
      {"A0"_s,"b1"_s,"32"_s},

      {"B0"_s,"a1"_s,"12"_s},
      {"B0"_s,"a1"_s,"22"_s},
      {"B0"_s,"a1"_s,"32"_s},

      {"B0"_s,"b1"_s,"12"_s},
      {"B0"_s,"b1"_s,"22"_s},
      {"B0"_s,"b1"_s,"32"_s},
      {"B0"_s,"b1"_s,"42"_s},

    };
    for( auto d:data ){
      pl[qtl::row()]=d;
    }
    static std::vector<qtl::expr>queries={
      (qtl::expr(qtl::op::column,std::string("1")) < qtl::expr(qtl::op::lit,qtl::interval("b"_s))),
      (qtl::expr(qtl::op::column,std::string("0")) <= qtl::expr(qtl::op::lit,qtl::interval("A0"_s))),
      (qtl::expr(qtl::op::column,std::string("1")) <  qtl::expr(qtl::op::lit,qtl::interval("b"_s))),
      qtl::expr(qtl::op::lit,qtl::kleen::T),
    };
    for( auto q:queries ){
      TRACE( std::cerr << "root:" << qtl::store::root << "\n"; );
      std::cerr <<  q.stringify() << "\n"; 
      for( auto r: pl[q] ){
	std::cerr << r << "\n";	
      }
     TRACE( qtl::store::dumpconfluence(); )
    }

    // §37 JOIN validation: store T1×T2 cross product, query with column(0)==column(2)
    // T1 = {("A","1"),("B","2"),("C","3")}, T2 = {("A","x"),("B","y"),("C","z")}
    // Expected: 3 matching rows where T1.key == T2.key
    {
      qtl::test jpl;
      std::vector<qtl::row> t1 = {{"A"_s,"1"_s}, {"B"_s,"2"_s}, {"C"_s,"3"_s}};
      std::vector<qtl::row> t2 = {{"A"_s,"x"_s}, {"B"_s,"y"_s}, {"C"_s,"z"_s}};

      for(auto& r1 : t1)
        for(auto& r2 : t2)
          jpl[qtl::row()] = r1 + r2;  // store [t1_key, t1_val, t2_key, t2_val]

      // column(0)==column(2): T1.key == T2.key
      auto join_key_eq =
        qtl::expr(qtl::op::column, std::string("0")) ==
        qtl::expr(qtl::op::column, std::string("2"));

      std::cerr << "\n§37 JOIN test: " << join_key_eq.stringify() << "\n";
      std::set<qtl::row> result;
      for(auto r : jpl[join_key_eq]){
        std::cerr << "  " << r << "\n";
        result.insert(r);
      }

      std::set<qtl::row> expected = {
        {"A"_s,"1"_s,"A"_s,"x"_s},
        {"B"_s,"2"_s,"B"_s,"y"_s},
        {"C"_s,"3"_s,"C"_s,"z"_s},
      };
      assert(result == expected);
      std::cerr << "§37 JOIN test PASSED (" << result.size() << " rows)\n";
    }

    // §38 SEARCH/MATCH: regex operators using re_interval NFA engine
    {
      qtl::test rpl;
      rpl[qtl::row()] = qtl::row{"apple"_s};
      rpl[qtl::row()] = qtl::row{"banana"_s};
      rpl[qtl::row()] = qtl::row{"apricot"_s};
      rpl[qtl::row()] = qtl::row{"cherry"_s};

      // SEARCH: column(0) SEARCH "an" — unanchored, finds "banana"
      auto search_expr = qtl::expr(qtl::op::search, {
        qtl::expr(qtl::op::column, std::string("0")),
        qtl::expr(qtl::op::lit, std::string("an"))
      });
      std::cerr << "\n§38 SEARCH test: " << search_expr.stringify() << "\n";
      std::set<qtl::row> search_result;
      for(auto r : rpl[search_expr]){
        std::cerr << "  " << r << "\n";
        search_result.insert(r);
      }
      std::set<qtl::row> search_expected = {qtl::row{"banana"_s}};
      assert(search_result == search_expected);
      std::cerr << "§38 SEARCH test PASSED (" << search_result.size() << " rows)\n";

      // MATCH: column(0) MATCH "a.*" — full-string, finds "apple" and "apricot"
      auto match_expr = qtl::expr(qtl::op::match, {
        qtl::expr(qtl::op::column, std::string("0")),
        qtl::expr(qtl::op::lit, std::string("a.*"))
      });
      std::cerr << "§38 MATCH test: " << match_expr.stringify() << "\n";
      std::set<qtl::row> match_result;
      for(auto r : rpl[match_expr]){
        std::cerr << "  " << r << "\n";
        match_result.insert(r);
      }
      std::set<qtl::row> match_expected = {qtl::row{"apple"_s}, qtl::row{"apricot"_s}};
      assert(match_result == match_expected);
      std::cerr << "§38 MATCH test PASSED (" << match_result.size() << " rows)\n";
    }

    // §38b F3 regression: Xfunc results must not freeze across evaluations
    // of the same expr node. The bug (tree.h:264 eval() guard narrowed to
    // `if(!cachevalue)`, combined with Xfunc unconditionally writing
    // t.cachevalue) meant a function-of-a-column's first computed result
    // was silently reused for every later evaluation, regardless of the
    // actual argument — e.g. NUMERIC_TO_STRING(column) would return row 0's
    // string for every subsequent row. Exercise the *same* expr node (same
    // mutable cachevalue slot) with two different "row" column vectors,
    // mirroring how a single predicate instance is reused across rows
    // during store traversal.
    {
      auto fexpr = qtl::expr(qtl::operation(qtl::op::function, std::string("NUMERIC_TO_STRING")),
                              { qtl::expr(qtl::op::column, std::string("0")) });
      std::vector<qtl::interval> row1{ qtl::interval(1) };
      std::vector<qtl::interval> row2{ qtl::interval(2) };
      auto r1 = fexpr.eval({}, qtl::intvec<lex::scalar>(row1));
      auto r2 = fexpr.eval({}, qtl::intvec<lex::scalar>(row2));
      std::stringstream s1, s2;
      s1 << r1; s2 << r2;
      std::cerr << "\n§38b F3 test: NUMERIC_TO_STRING(col0) row1=" << s1.str()
                << " row2=" << s2.str() << "\n";
      assert( s1.str().find('1') != std::string::npos );
      assert( s2.str().find('2') != std::string::npos );  // fails if frozen at row1's value
      assert( s1.str() != s2.str() );
      std::cerr << "§38b F3 test PASSED\n";
    }

    // §39 F2 regression: MATCH interval pruning vs linear-scan oracle.
    // Xmatch (tree.h) drops the ±ε boundary encoding when passing vertex
    // interval bounds to nfa_intersects_interval, which treats hi as
    // exclusive — a subtree whose inclusive upper bound is exactly a matching
    // string gets pruned and its rows silently vanish from results.
    // Oracle: nfa_match over every inserted key (same predicate Xmatch applies
    // to point values), so store results must equal the linear scan exactly.
    // (Fixed by F2: Xmatch now passes ±ε openness flags to
    // nfa_intersects_interval; the assert below is unconditional.)
    {
      int f2_failures = 0;

      // (a) Eval-level: exercise the Xmatch interval branch directly through
      // the traversal contract, optexpr::admits(per-column intervals).
      // As of 2026-07 no end-to-end query reaches this branch (traversal only
      // ever presents point operands — verified by instrumentation), so this
      // is the only test that pins its semantics before pruning is wired in.
      {
        auto match_expr = qtl::expr(qtl::op::match, {
          qtl::expr(qtl::op::column, std::string("0")),
          qtl::expr(qtl::op::lit, std::string("abc"))
        });
        struct icase { qtl::interval iv; qtl::kleen forbid; const char *why; };
        const icase cases[] = {
          // inclusive hi == the only matching string: F here silently drops rows
          { "aa"_s <= x::x <= "abc"_s, qtl::kleen::F, "hi inclusive, hi matches" },
          // matching string strictly inside: must never be F
          { "ab"_s <= x::x <= "abd"_s, qtl::kleen::F, "match interior" },
          // inclusive lo == the only matching string
          { "abc"_s <= x::x <= "abz"_s, qtl::kleen::F, "lo inclusive, lo matches" },
          // exclusive hi == the only matching string: T/U would be a
          // wrong-direction fix (must stay prunable); F expected, forbid T
          { "aa"_s <= x::x < "abc"_s, qtl::kleen::T, "hi exclusive, hi matches" },
        };
        for( const auto &c : cases ){
          std::vector<qtl::interval> ivv{c.iv};
          qtl::kleen k = qtl::optexpr<qtl::interval,qtl::intvec<lex::scalar>>(match_expr)
                      .admits(qtl::intvec<lex::scalar>(ivv));
          std::cerr << "§39a MATCH 'abc' admits " << c.iv << " = " << k << "\n";
          if( k == c.forbid ){
            ++f2_failures;
            std::cerr << "§39a FAIL (" << c.why << "): got " << k << "\n";
          }
        }
      }

      // (b) End-to-end model comparison: qtl::test cross-checks store against
      // the linear-scan model internally; on top of that, verify against an
      // independent nfa_match oracle. The backing store is shared across the
      // qtl::test instances above, so check both directions relative to our
      // keys instead of set equality: no key row may go missing (the F2
      // pruning failure mode), and every returned row must actually match
      // (point-semantics check).
      qtl::test bpl;
      std::vector<std::string> keys;
      for(char a='a';a<='e';++a){
        keys.push_back(std::string{a});
        for(char b='a';b<='e';++b){
          keys.push_back(std::string{a,b});
          for(char c='a';c<='e';++c){
            keys.push_back(std::string{a,b,c});
          }
        }
      }
      for( const auto &k : keys ){
        bpl[qtl::row()] = qtl::row{lex::string(k)};
      }

      for( std::string pat : {"abc", "eee", "ab.", ".*c", "b.*", "c*"} ){
        auto match_expr = qtl::expr(qtl::op::match, {
          qtl::expr(qtl::op::column, std::string("0")),
          qtl::expr(qtl::op::lit, pat)
        });
        std::set<qtl::row> got;
        for( auto r : bpl[match_expr] ){ got.insert(r); }
        auto n = qtl::regex_to_nfa(pat);
        for( const auto &k : keys ){        // no matching key row may be missing
          if( qtl::nfa_match(n, k) && !got.count(qtl::row{lex::string(k)}) ){
            ++f2_failures;
            std::cerr << "§39b MATCH '" << pat << "' missing: " << k << "\n";
          }
        }
        for( const auto &r : got ){         // every returned row must match
          if( r.size()==1 && !qtl::nfa_match(n, (std::string)r[0]) ){
            ++f2_failures;
            std::cerr << "§39b MATCH '" << pat << "' spurious: " << r << "\n";
          }
        }
      }

      if( f2_failures ){
        std::cerr << "§39 F2 regression: " << f2_failures << " failure(s)\n";
      }else{
        std::cerr << "§39 F2 regression test PASSED\n";
      }
      assert(f2_failures == 0);
    }

    // §40 F1 regression: exceptions thrown inside a recursive_generator body
    // must propagate to the consumer (previously unhandled_exception called
    // std::terminate). Covers: root throw mid-stream, nested-child throw,
    // child throwing before its first yield (sync completion), and a root
    // throwing before any yield (rethrow from begin()).
    {
      struct f1_err {};
      { // direct: root yields once then throws; rethrown from operator++
        auto direct = []() -> recursive_generator<int> {
          co_yield 1;
          throw f1_err{};
        };
        bool caught = false; int got = 0;
        try { for( auto v : direct() ){ got = v; } }
        catch( const f1_err& ){ caught = true; }
        assert(caught && got == 1);
      }
      { // nested: child throws after yielding through the parent chain
        auto child  = []() -> recursive_generator<int> { co_yield 2; throw f1_err{}; };
        auto parent = [&]() -> recursive_generator<int> {
          co_yield 10;
          auto g = child();
          co_yield g;
          co_yield 99; // must never be reached
        };
        bool caught = false; int sum = 0;
        try { for( auto v : parent() ){ sum += v; } }
        catch( const f1_err& ){ caught = true; }
        assert(caught && sum == 12);
      }
      { // child throws before its first yield: rethrows at the co_yield in parent
        auto child0  = []() -> recursive_generator<int> { throw f1_err{}; co_return; };
        auto parent0 = [&]() -> recursive_generator<int> {
          co_yield 1;
          auto g = child0();
          co_yield g;
          co_yield 99;
        };
        bool caught = false; int sum = 0;
        try { for( auto v : parent0() ){ sum += v; } }
        catch( const f1_err& ){ caught = true; }
        assert(caught && sum == 1);
      }
      { // root throws before any yield: rethrown from begin()
        auto immediate = []() -> recursive_generator<int> { throw f1_err{}; co_return; };
        bool caught = false;
        try { for( auto v : immediate() ){ (void)v; } }
        catch( const f1_err& ){ caught = true; }
        assert(caught);
      }
      std::cerr << "§40 F1 exception propagation test PASSED\n";
    }

    // §41 F13: chained C++ comparisons on expr rewrite into conjunctions:
    // `lo < col < hi` builds lo<col && col<hi (with plain values on either
    // side), not less(less(lo,col),hi). Pinned by decision 2026-07-03.
    // Also covers the Xlogical fix: logical_and/or evaluate in the kleen
    // domain (T&&T was previously U, so conjunctions matched nothing).
    // Queries go through cpl.s (store) with an admits()-oracle: the backing
    // store is shared across qtl::test instances, so the model/store
    // comparison wrapper would report the other blocks' rows as divergence.
    {
      qtl::test cpl;
      for( std::string k : {"a","b","c","d","e"} ){
        cpl[qtl::row()] = qtl::row{lex::string(k)};
      }
      auto adm = [](const qtl::expr &e, const qtl::row &r){
        std::vector<qtl::interval> ivv;
        for( const auto &c : r ){ ivv.push_back(qtl::interval(c)); }
        return qtl::optexpr<qtl::interval,qtl::intvec<lex::scalar>>(e)
                 .admits(qtl::intvec<lex::scalar>(ivv));
      };
      auto col = qtl::expr(qtl::op::column, std::string("0"));
      auto band = "a"_s < col < "e"_s;   // value operands on both sides
      std::cerr << "§41 chained cmp: " << band.stringify() << "\n";
      assert(band.stringify().find("&&") != std::string::npos);
      // eval-level truth (kleen-domain conjunction)
      assert(adm(band, qtl::row{"b"_s}) == qtl::kleen::T);
      assert(adm(band, qtl::row{"a"_s}) == qtl::kleen::F);
      assert(adm(band, qtl::row{"e"_s}) == qtl::kleen::F);
      // store-level: exact agreement with the per-row oracle over ALL rows
      std::set<qtl::row> want, got;
      for( auto r : cpl.s[std::vector<lex::scalar>{}] ){
        if( adm(band, r) == qtl::kleen::T ){ want.insert(r); }
      }
      for( auto r : cpl.s[band] ){ got.insert(r); }
      if( got != want ){
        for( const auto &r : want ){ if( !got.count(r) ){ std::cerr << "§41 store missing: " << r << "\n"; } }
        for( const auto &r : got ){ if( !want.count(r) ){ std::cerr << "§41 store extra: " << r << "\n"; } }
      }
      assert(got == want);
      for( std::string k : {"b","c","d"} ){
        assert(got.count(qtl::row{lex::string(k)}));
      }
      assert(!got.count(qtl::row{"a"_s}) && !got.count(qtl::row{"e"_s}));
      std::cerr << "§41 F13 chained comparison test PASSED (" << got.size() << " rows)\n";
    }

    // §42 A1: WARN runtime sink (out.h). Two checks:
    // (a) the suite's own happy-path queries never trigger a WARN(...) call
    //     -- WARN sites (tree.h Xfunc fallthrough, store.h dedup_search's
    //     model/store divergence checks) fire only on genuine invariant
    //     violations, so a normal §37-style insert+query round trip should
    //     leave warn_count unchanged. Route warn_stream to nullptr (via
    //     qtl::warn()'s null-streambuf fallback) for the duration so a
    //     false-positive warning wouldn't spam stderr, and confirm the
    //     count.
    // (b) the WARN macro/sink mechanism itself: swap in an ostringstream
    //     and invoke WARN(...) directly -- both the counter and the
    //     stream-redirection must work, independent of any store logic.
    {
      unsigned long before = qtl::warn_count;
      qtl::warn_stream = nullptr;
      {
        // qtl::test instances share one backing store within a process run
        // (see SONNET_FIX_INSTRUCTIONS.md / CODEBASE_GUIDE.md), so a
        // prefix-less query here would also pick up rows inserted by
        // earlier §-blocks; query cpl.s directly with the specific rows
        // just inserted instead of asserting an exact result count.
        qtl::test wpl;
        wpl[qtl::row()] = qtl::row{"warnsink_x"_s};
        wpl[qtl::row()] = qtl::row{"warnsink_y"_s};
        std::set<qtl::row> seen;
        for( auto r : wpl.s[qtl::row{"warnsink_x"_s}] ){ seen.insert(r); }
        for( auto r : wpl.s[qtl::row{"warnsink_y"_s}] ){ seen.insert(r); }
        assert(seen.count(qtl::row{"warnsink_x"_s}));
        assert(seen.count(qtl::row{"warnsink_y"_s}));
      }
      qtl::warn_stream = &std::cerr;
      assert(qtl::warn_count == before);
      std::cerr << "§42a WARN silent-stream suite-path test PASSED (0 warnings)\n";

      std::ostringstream oss;
      qtl::warn_stream = &oss;
      unsigned long before2 = qtl::warn_count;
      WARN( qtl::warn() << "x"; );
      qtl::warn_stream = &std::cerr;
      assert(qtl::warn_count == before2 + 1);
      assert(oss.str() == "x");
      std::cerr << "§42b WARN macro unit test PASSED\n";
    }

    // §43 B1: `constant_subtree`-gated memo (tree.h operation::eval()) vs.
    // the old F3 guard, which only ever memoized a *nullary* functab call
    // (`!v.empty()` always bypassed the cache for any function with
    // arguments, constant or not). COUNT_CALLS (tree.h functab, pure=true)
    // increments qtl::count_calls_counter on every real invocation; wrap it
    // around a constant literal-only subexpression vs. a column-dependent
    // one and evaluate the *same* expr node repeatedly (mirroring §38b's
    // "same mutable slot reused across rows" pattern).
    {
      // COUNT_CALLS(1+1): the arg subtree is lit+lit -- no column, no
      // unresolved name -- so the whole function-call node is a
      // constant_subtree and should memoize: N repeated eval() calls on the
      // same node must invoke the underlying lambda exactly once. Under the
      // pre-B1 F3 guard this would NOT have memoized (v is non-empty: the
      // function has one argument), so this specifically exercises the new
      // structural rule, not just the old nullary case.
      auto one_plus_one = qtl::expr(qtl::op::plus,
        { qtl::expr(qtl::operation(qtl::op::lit,qtl::interval(1))),
          qtl::expr(qtl::operation(qtl::op::lit,qtl::interval(1))) });
      auto const_fexpr = qtl::expr(qtl::operation(qtl::op::function, std::string("COUNT_CALLS")),
                                    { one_plus_one });
      unsigned long before_const = qtl::count_calls_counter;
      for( int i=0;i<3;++i ){
        std::vector<qtl::interval> cols{ qtl::interval(i) }; // unused by this expr; varies to mimic per-row calls
        const_fexpr.eval({}, qtl::intvec<lex::scalar>(cols));
      }
      unsigned long const_calls = qtl::count_calls_counter - before_const;
      std::cerr << "§43 constant subexpr COUNT_CALLS(1+1): " << const_calls
                << " call(s) across 3 evaluations\n";
      assert( const_calls == 1 );

      // COUNT_CALLS(column(0)): the arg is a column reference -- not
      // constant -- so the function-call node is NOT a constant_subtree and
      // must evaluate fresh every time (F3's original concern: a per-row
      // function must not freeze).
      auto row_fexpr = qtl::expr(qtl::operation(qtl::op::function, std::string("COUNT_CALLS")),
                                  { qtl::expr(qtl::op::column, std::string("0")) });
      unsigned long before_row = qtl::count_calls_counter;
      for( int i=0;i<3;++i ){
        std::vector<qtl::interval> cols{ qtl::interval(i) };
        row_fexpr.eval({}, qtl::intvec<lex::scalar>(cols));
      }
      unsigned long row_calls = qtl::count_calls_counter - before_row;
      std::cerr << "§43 per-row COUNT_CALLS(column(0)): " << row_calls
                << " call(s) across 3 evaluations\n";
      assert( row_calls == 3 );

      std::cerr << "§43 B1 constant_subtree memo test PASSED\n";
    }

    // §44 C2b.2b: adaptive split trigger + interior pruning, end-to-end, on
    // a fresh 1,110-key single-column store (10 letters a..j x {1,2,3}
    // chars = 10+100+1000 -- the same dataset PHASE2_PLAN.md's C1
    // investigation used). A first selective query (col < "e") exhausts the
    // (initially single, flat) leaf and crosses split_leaf's fail threshold
    // (>2 -- store.h ~1294/~1517 above), committing a real interior vertex;
    // a second, identical query then actually walks that interior vertex and
    // prunes the non-matching child. Query dpl.s directly (not through the
    // qtl::test model-comparison wrapper -- the backing store is shared
    // across qtl::test instances in this binary (root[] is a single static
    // map -- see PHASE2_PLAN.md C2b step 2 risk note), so both the wrapper
    // AND a naive "want == got" oracle over just our own 1,110 keys would
    // wrongly flag earlier §-blocks' rows that also happen to satisfy
    // col0 < "e" (e.g. "apple", "A0", ...) as spurious. Oracle instead
    // mirrors §39b's tolerant, direction-split style: (1) none of *our*
    // known-matching keys may be missing from the result (unambiguous by
    // direct string comparison); (2) every row actually returned must
    // itself genuinely satisfy the predicate (checked via the same
    // admits()-based per-row oracle §41 uses) -- true regardless of which
    // §-block a row came from.
    {
      qtl::test dpl;
      std::vector<std::string> keys44;
      for(char a='a';a<='j';++a){
        keys44.push_back(std::string{a});
        for(char b='a';b<='j';++b){
          keys44.push_back(std::string{a,b});
          for(char c='a';c<='j';++c){
            keys44.push_back(std::string{a,b,c});
          }
        }
      }
      assert(keys44.size() == 1110);
      for( const auto &k : keys44 ){
        dpl[qtl::row()] = qtl::row{lex::string(k)};
      }
      auto pred44 = qtl::expr(qtl::op::less, {
        qtl::expr(qtl::op::column, std::string("0")),
        qtl::expr(qtl::op::lit, std::string("e"))
      });
      auto adm44 = [](const qtl::expr &e, const qtl::row &r){
        std::vector<qtl::interval> ivv;
        for( const auto &c : r ){ ivv.push_back(qtl::interval(c)); }
        return qtl::optexpr<qtl::interval,qtl::intvec<lex::scalar>>(e)
                 .admits(qtl::intvec<lex::scalar>(ivv));
      };
      int f44_failures = 0;
      auto check44 = [&](const std::set<qtl::row> &got, const char *pass){
        for( const auto &k : keys44 ){        // no matching key of OURS may be missing
          if( k < "e" && !got.count(qtl::row{lex::string(k)}) ){
            ++f44_failures;
            std::cerr << "§44 store missing (" << pass << "): " << k << "\n";
          }
        }
        for( const auto &r : got ){            // every returned row must genuinely match
          if( adm44(pred44, r) != qtl::kleen::T ){
            ++f44_failures;
            std::cerr << "§44 store spurious (" << pass << "): " << r << "\n";
          }
        }
      };

      qtl::traversal_stats::reset();
      std::set<qtl::row> got44a;
      for( auto r : dpl.s[pred44] ){ got44a.insert(r); } // triggers split_leaf on leaf exhaustion
      std::cerr << "§44 traversal_stats (pass 1, pre-split): ";
      qtl::traversal_stats::print(std::cerr);
      check44(got44a, "pass 1");

      qtl::traversal_stats::reset();
      std::set<qtl::row> got44b;
      for( auto r : dpl.s[pred44] ){ got44b.insert(r); } // now walks the split structure
      std::cerr << "§44 traversal_stats (pass 2, post-split): ";
      qtl::traversal_stats::print(std::cerr);
      check44(got44b, "pass 2");

      assert(f44_failures == 0);
      assert(qtl::traversal_stats::vertices_visited > 1);
      assert(qtl::traversal_stats::vertices_pruned > 0);
      std::cerr << "§44 C2b adaptive split trigger test PASSED (" << got44b.size() << " rows)\n";
    }

    // §45 C2c: interior-vertex pruning is exact. Oracle: the engine's own
    // per-row verdict over EVERY row in the (shared) store; a pruned query
    // must return exactly those rows. Covers operators that must not prune
    // (arithmetic, functions: interval evaluation of them rejected ranges
    // holding matching rows) as well as those that may.
    {
      using qtl::op;
      qtl::test epl;
      const std::vector<double> nums45{-100,-10,-2,-1,-0.5,0,0.5,1,2,3,10,11,100};
      for( auto d : nums45 ){
        epl[qtl::row()] = qtl::row{lex::string(qtl::interval(d).l().value().raw())};
        for( std::string t : {"a","b","c","d","x"} ){ // two-column rows
          epl[qtl::row()] = qtl::row{lex::string(qtl::interval(d).l().value().raw()), lex::string(t)};
        }
      }
      auto col = [](const char *i){ return qtl::expr(op::column, std::string(i)); };
      auto lit = [](const auto &v){ return qtl::expr(qtl::operation(op::lit, qtl::interval(v))); };
      auto bin = [](op o, const qtl::expr &a, const qtl::expr &b){ return qtl::expr(o, {a, b}); };
      auto un  = [](op o, const qtl::expr &a){ return qtl::expr(o, {a}); };
      auto fn  = [](const char *n, const qtl::expr &a){
        return qtl::expr(qtl::operation(op::function, std::string(n)), {a});
      };
      auto adm = [](const qtl::expr &e, const qtl::row &r){
        std::vector<qtl::interval> ivv;
        for( const auto &c : r ){ ivv.push_back(qtl::interval(c)); }
        return qtl::optexpr<qtl::interval,qtl::intvec<lex::scalar>>(e)
                 .admits(qtl::intvec<lex::scalar>(ivv));
      };
      const auto c0 = col("0");
      const auto lt = bin(op::less, c0, lit(1.0));
      const auto m  = bin(op::match, c0, lit(std::string("a.*")));
      const std::vector<qtl::expr> preds{
        lt, bin(op::greater, c0, lit(1.0)), bin(op::less_equal, c0, lit(0.0)),
        bin(op::greater_equal, c0, lit(0.0)), bin(op::equal_to, c0, lit(2.0)),
        bin(op::not_equal_to, c0, lit(2.0)), m, bin(op::match, c0, lit(std::string("b|ca"))),
        bin(op::logical_and, lt, bin(op::greater, c0, lit(-2.0))),
        bin(op::logical_or, lt, bin(op::greater, c0, lit(10.0))),
        un(op::complement, lt), un(op::complement, m),
        un(op::complement, bin(op::less, col("1"), lit(std::string("c")))),
        bin(op::less, c0, col("1")),
        bin(op::less, col("1"), lit(std::string("c"))),
        // unknown (standing in for an opaque part) under each transparent op
        un(op::complement, bin(op::search, c0, lit(std::string("a")))),
        un(op::complement, bin(op::less, bin(op::minus, lit(1.0), c0), lit(0.0))),
        bin(op::logical_or, bin(op::search, c0, lit(std::string("a"))), lt),
        bin(op::logical_and, bin(op::search, c0, lit(std::string("a"))), lt),
        // opaque: must not prune through any of these
        un(op::logical_not, lt), bin(op::search, c0, lit(std::string("a"))),
        bin(op::less, bin(op::plus, c0, lit(1.0)), lit(2.0)),
        bin(op::less, bin(op::minus, lit(1.0), c0), lit(0.0)),
        bin(op::less, bin(op::multiplies, c0, lit(-2.0)), lit(1.0)),
        bin(op::greater, fn("ABS", c0), lit(2.0)),
        bin(op::equal_to, fn("NUMERIC_TO_STRING", c0), lit(std::string("-100"))),
      };
      // every operator OP_TABLE lets speak for a range must appear above
      std::set<op> used;
      std::function<void(const qtl::tree<qtl::operation<>>&)> walk =
        [&](const qtl::tree<qtl::operation<>> &t){
          used.insert(t.o);
          for( auto const &b:t.branches ){ walk(b); }
        };
      for( auto const &e:preds ){ walk(e); }
#define X(n,a,o_,f,p,c) \
      if( qtl::capability(op::n)!=qtl::range_capability::opaque && !used.count(op::n) ){ \
        std::cerr << "§45 no predicate exercises op::" #n "\n"; assert(false); \
      }
      OP_TABLE
#undef X
      int f45_failures = 0;
      std::vector<unsigned long> pruned45(preds.size()), want45(preds.size());
      for( int pass=0; pass<2; ++pass ){ // pass 2 sees pass 1's splits
        for( std::size_t n=0; n<preds.size(); ++n ){
          const auto &e = preds[n];
          std::set<qtl::row> want, got;
          for( auto r : epl.s[std::vector<lex::scalar>{}] ){
            if( adm(e, r) == qtl::kleen::T ){ want.insert(r); }
          }
          qtl::traversal_stats::reset();
          for( auto r : epl.s[e] ){ got.insert(r); }
          pruned45[n] += qtl::traversal_stats::vertices_pruned;
          want45[n] = want.size();
          if( got != want ){
            ++f45_failures;
            std::cerr << "§45 FAIL pass " << pass << " " << e.stringify()
                      << ": want " << want.size() << " rows, got " << got.size() << "\n";
          }
        }
      }
      for( std::size_t n=0; n<preds.size(); ++n ){
        std::cerr << "§45 rows=" << want45[n] << " pruned=" << pruned45[n]
                  << "  " << preds[n].stringify() << "\n";
      }
      assert(f45_failures == 0);
      // Exactness alone would be met by never pruning. So each predicate made
      // only of pruning and transparent operators must also prune, except two
      // that cannot: != and NOT MATCH (MATCH never says T over a range).
      for( std::size_t n=0; n<preds.size(); ++n ){
        used.clear();
        walk(preds[n]);
        bool opaque=false;
        for( auto o : used ){
          opaque = opaque || (o!=op::column && o!=op::lit &&
                              qtl::capability(o)==qtl::range_capability::opaque);
        }
        const bool cannot = used.count(op::not_equal_to) ||
          (used.count(op::complement) && used.count(op::match));
        if( !opaque && !cannot ){ assert(pruned45[n] > 0); }
      }
      // MATCH's interval branch is reached end to end. The boundaries it
      // prunes against come from earlier comparison queries: MATCH itself
      // contributes no split hints.
      qtl::traversal_stats::reset();
      for( auto r : epl.s[bin(op::match, c0, lit(std::string("aaa")))] ){ (void)r; }
      std::cerr << "§45 MATCH traversal_stats: ";
      qtl::traversal_stats::print(std::cerr);
      assert(qtl::traversal_stats::vertices_pruned > 0);
      std::cerr << "§45 C2c exact pruning test PASSED (" << preds.size() << " predicates)\n";
    }

    // §46 a handle's prefix restricts it: queries (and so SQL FROM, and SQL
    // DELETE, which deletes what a query returns) must not see other prefixes.
    // Also checks insert and delete after adaptive splits.
    {
      qtl::store s46;
      auto row = [](std::initializer_list<std::string> v){
        qtl::row r; for( auto const &x:v ){ r.push_back(lex::scalar(x)); } return r;
      };
      auto pre = [&](std::initializer_list<std::string> v){
        std::vector<lex::scalar> p; for( auto const &x:v ){ p.push_back(lex::scalar(x)); } return p;
      };
      const std::vector<lex::scalar> all;
      int f46 = 0;
      auto expect = [&](const char *what, qtl::store::lval h, const std::set<qtl::row> &want){
        std::set<qtl::row> got;
        for( auto r : h ){ got.insert(r); }
        if( got != want ){
          ++f46;
          std::cerr << "§46 FAIL " << what << ": want " << want.size() << " rows, got " << got.size() << "\n";
        }
      };
      std::set<qtl::row> a, b;
      for( char c='a'; c<='m'; ++c ){
        for( char d='a'; d<='e'; ++d ){
          a.insert(row({"t46a", std::string{c,d}}));
          b.insert(row({"t46b", std::string{c,d}}));
        }
      }
      for( auto const &r:a ){ s46[all] = r; }
      for( auto const &r:b ){ s46[all] = r; }
      s46[all] = row({"t46"}); // shorter than any two-element prefix
      auto col1 = qtl::expr(qtl::op::column, std::string("1"));
      auto low = col1 < std::string("c");
      auto below = [](const std::set<qtl::row> &v){
        std::set<qtl::row> w;
        for( auto const &r:v ){ if( r[1] < lex::scalar(std::string("c")) ){ w.insert(r); } }
        return w;
      };
      for( int pass=0; pass<2; ++pass ){ // pass 2 sees pass 1's splits
        expect("prefix", s46[pre({"t46a"})], a);
        expect("other prefix", s46[pre({"t46b"})], b);
        expect("prefix + filter", s46[pre({"t46a"})][low], below(a));
        expect("unused prefix", s46[pre({"t46-none"})], {});
        expect("unused prefix + filter", s46[pre({"t46-none"})][low], {});
        expect("two-element prefix", s46[pre({"t46a","bb"})], {row({"t46a","bb"})});
      }
      // the checks around here are only "after split" if the index has split
      qtl::traversal_stats::reset();
      expect("split index", s46[pre({"t46a"})][low], below(a));
      assert(qtl::traversal_stats::vertices_visited > 1);
      // insert after splitting, through a prefix handle
      s46[pre({"t46a"})] = row({"a0"});
      s46[pre({"t46a"})] = row({"z0"});
      a.insert(row({"t46a","a0"}));
      a.insert(row({"t46a","z0"}));
      expect("insert after split", s46[pre({"t46a"})], a);
      expect("insert after split + filter", s46[pre({"t46a"})][low], below(a));
      // delete what a filtered query returns, as SQL DELETE does
      std::vector<qtl::row> doomed;
      for( auto r : s46[pre({"t46a"})][low] ){ doomed.push_back(r); }
      for( auto const &r:doomed ){
        s46[std::vector<lex::scalar>(r.begin(), r.end())] = nullptr;
        a.erase(r);
      }
      expect("after delete: a", s46[pre({"t46a"})], a);
      expect("after delete: b untouched", s46[pre({"t46b"})], b);
      expect("after delete: a filtered", s46[pre({"t46a"})][low], {});
      assert(f46 == 0);
      std::cerr << "§46 prefix restriction test PASSED (" << a.size() << " + " << b.size() << " rows)\n";
    }

    // §47 a second filter narrows the first
    {
      qtl::store s47;
      const std::vector<lex::scalar> t{lex::scalar(std::string("t47"))};
      for( std::string k : {"a","b","c","d"} ){ s47[t] = qtl::row{lex::scalar(k)}; }
      auto col1 = qtl::expr(qtl::op::column, std::string("1"));
      std::set<qtl::row> got;
      for( auto r : s47[t][col1 > std::string("a")][col1 < std::string("d")] ){ got.insert(r); }
      assert(got.size() == 2);
      std::cerr << "§47 filter composition test PASSED\n";
    }

    // §48 any byte sequence: stored, queried, split on, saved and loaded
    {
      using std::string;
      qtl::store s48;
      qtl::store::root.clear();
      const std::vector<lex::scalar> all;
      const std::vector<string> vals{"", string(1,'\0'), string(2,'\0'), string("a\0b",3), string("a\0\x80",3), string("\0\xfe",2),
        string(70,'\0'), "\xff\xff\xff\xfd", "\xff\xff\xff\xff", "b", "a", string("a\0",2), string("\0\xff",2), "\x80"};
      std::set<std::vector<string>> want;
      for( auto const &a : vals ){
        s48[all] = qtl::row{lex::scalar(a)};
        want.insert({a});
        for( auto const &b : vals ){
          s48[all] = qtl::row{lex::scalar(a), lex::scalar(b)};
          want.insert({a,b});
        }
      }
      // rows that differ only in where a NUL-led pair sits must stay distinct:
      // one value "a NUL X b" against the two values "a", "b"
      for( const char *x : {"|","}","~","\x7f"} ){
        const string one = string("a\0",2)+x+"b";
        s48[all] = qtl::row{lex::scalar(one)};
        want.insert({one});
      }
      auto rows = [&](qtl::store::lval h){
        std::set<std::vector<string>> got;
        for( auto r : h ){ std::vector<string> v; for( auto const &c : r ){ v.push_back((string)c); } got.insert(v); }
        return got;
      };
      int f48 = 0;
      auto expect = [&](const char *what, bool ok){ if( !ok ){ ++f48; std::cerr << "§48 FAIL " << what << "\n"; } };
      expect("stored rows read back", rows(s48[all])==want);
      // a filter whose constant is itself awkward, so index boundaries are too
      const string bound("a\0\x80",3);
      auto pred = qtl::expr(qtl::op::less, {qtl::expr(qtl::op::column, string("0")), qtl::expr(qtl::op::lit, bound)});
      std::set<std::vector<string>> below;
      for( auto const &r : want ){ if( r[0]<bound ){ below.insert(r); } }
      for( int pass=0; pass<3; ++pass ){ expect("filtered query", rows(s48[pred])==below); }
      auto search = qtl::expr(qtl::op::search, {qtl::expr(qtl::op::column, string("0")), qtl::expr(qtl::op::lit, string("b"))});
      expect("SEARCH past a NUL", rows(s48[all][search]).count({string("a\0b",3)}));
      const char *file = "store48.tmp";
      s48.save(file);
      qtl::store::root.clear();
      s48.get(file);
      std::remove(file);
      expect("rows survive save and load", rows(s48[all])==want);
      expect("filtered query after load", rows(s48[pred])==below);
      qtl::store::root.clear();
      assert(f48 == 0);
      std::cerr << "§48 byte sequence test PASSED (" << want.size() << " rows)\n";
    }

    exit(0);
  }
#endif

#if 0
  std::cerr << &pl << "\n";
  std::cerr << __LINE__ << '\n';
  auto l = pl[{ "12"_s }];
  auto b = l.begin();
  //  assert(b.it().r());
  // auto e = l.end();
  // std::cerr << (b != e) << '\n';
  for( auto x : pl[{ "12"_s }] ){ 
    //    std::cerr << x.first << ":" << x.second  << "\n";
    std::cerr << x << "\n";
  }
#endif

  std::vector<std::string>ops={"<","<=","=",">=",">","!="};
  std::deque<long>pos={0,0,0};
  while( !std::cin.eof() ){
    auto r=rndrow();
    TRACE( std::cerr << "r=" << r << '\n'; )
      if( r.size()>1 && !uniq.count(r) ){
	  int n=1+(rnd(0,rnd(0,std::max(r.size(),(size_t)2)-2)));
          auto k=qtl::row(r.begin(),r.begin()+n);
          auto v=qtl::row(r.begin()+n,r.end());
          std::cerr << '[' << k <<  "]=" <<  v << '\n';
	  pl[k]=v;      
	  uniq.insert(r);
    }else if( pl.m.base.size() ){
	int o=rnd(0,ops.size()+1);
	int m=rnd(0,pl.m.base.size()-1);
        r=pl.m.base[m];
        TRACE( std::cerr << "m[" << m << "]==" << r << '\n'; )
	if( o>ops.size() ){
	    TRACE( std::cerr << '[' << r <<  "]=nullptr" << '\n'; )
	     //pl[r]=nullptr;      
	    //if( rnd(0,log(pl.m.base.size())) > r.size() ){
	    // int n=rnd(0,r.size()-1); 
	    //  NOTRACE( std::cerr << '[' << "col."<<n << "=" << r[n] <<  "]=nullptr" << '\n'; )
	    //}
	}else if( o==ops.size() ){
	    int n=rnd(1,r.size()-1); 
	    while( ((r[n]=rndstring(n)), uniq.count(r)) ){}
	    //n=1+(rnd(0,rnd(0,std::max(r.size(),(size_t)2)-2)));
          auto k=qtl::row(r.begin(),r.begin()+n);
          auto v=qtl::row(r.begin()+n,r.end());
          std::cerr << '[' << k <<  "]=" <<  v << '\n';
	  pl[k]=v;      
	  uniq.insert(r);
	}else{
    	    int n=rnd(0,r.size()-1); 
            auto k=qtl::row(r.begin(),r.begin()+(n>1?rnd(0,n-1):0));
	    //int o=rnd(0,ops.size()-1);
	    auto op=ops[o];

    	    std::cerr << "pl[" << k << "][ " << "col."<<n << op << r[n] <<  " ]" << '\n';

	    std::ostringstream s;
            s<<n;
	    qtl::expr col=qtl::expr(qtl::op::column,s.str());
	    qtl::expr val=qtl::expr(qtl::op::lit,qtl::interval(r[n]));

	    NOTRACE( std::cerr << col.stringify() << op << val.stringify() << "\n"; )
	      qtl::op cmp=std::vector<qtl::op>{qtl::op::less,qtl::op::less_equal,qtl::op::equal_to,qtl::op::greater_equal,qtl::op::greater,qtl::op::not_equal_to}[o];

	    qtl::expr e(cmp,{col,val});
	    NOTRACE( std::cerr << e.stringify() << "\n"; )
	    NOTRACE( pl.write(); )
	    for( auto r:pl[k][ e ] ){
		std::cerr << r << "\n";
            }
	}
    }
    TRACE( std::cerr << "m.size()=" << pl.m.base.size() << '\n'; )
      if( pl.m.base.size()==10 ){
	;TRACE( std::cerr << "debughook\n"; );
      }
      NOTRACE(  pl.s.write(); )
      if( rnd(1.0/sqrt(1.0+pl.m.base.size())) ){
	qtl::store::root.save("s.tmp");
	qtl::store::root.get("s.tmp");
      }

    pos.pop_front();
    pos.push_back(rnd.tellg());
    static auto p2=[](long n){ return n & -n; };
    static auto m2=[](long n){ return p2(n)-1; };
    static auto next_power_2=[](long n){
      n -= 1;
      n |= n>>1;
      n |= n>>2;
      n |= n>>4;
      n |= n>>8;
      return n+1;
    };

    long m=m2(pos[0])|m2(pos[1])|3;
    long s=next_power_2(pos.back()&m)+(pos.back()&~m);

    TRACE( qtl::cout << pos << "->" << s << "=" << std::oct << s << std::dec << '\n'; )

    TRACE( qtl::cout << m2(pos[0]) << "|" << m2(pos[1]) << "|3 = " << m << '\n'; )
    TRACE( qtl::cout << "np2(" << (pos.back()&m) << ")+" << (pos.back()&~m) << "\n"; )
    rnd.seekg(s);
    pos.back()=s;
  }
//  TRACE( pl.s.write(); )
//  qtl::store::root.save("s.");
TRACE( std::cerr << "root:" << qtl::store::root << "\n"; );
#if 0
TRACE( std::cerr << "confluence:" << qtl::store::confluence << "\n"; ); // 
/*
./qtl/store.h:3338:35: error: use of overloaded operator '<<' is ambiguous (with operand types 'basic_ostream<char, std::__1::char_traits<char> >' and 'std::map<path, std::optional<std::vector<splits> > >')
./qtl/out.h:602:23: note: candidate function [with T = std::__1::map<qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > >, std::__1::less<qtl::store::path>, std::__1::allocator<std::__1::pair<const qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > > > > >, $1 = void, $2 = std::__1::__map_iterator<std::__1::__tree_iterator<std::__1::__value_type<qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > > >, std::__1::__tree_node<std::__1::__value_type<qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > > >, void *> *, long> >]
static  std::ostream& operator<<(std::ostream& os, const T& obj)
                      ^
./qtl/store.h:647:26: note: candidate function [with T = std::__1::map<qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > >, std::__1::less<qtl::store::path>, std::__1::allocator<std::__1::pair<const qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > > > > >, $1 = void, $2 = std::__1::__map_iterator<std::__1::__tree_iterator<std::__1::__value_type<qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > > >, std::__1::__tree_node<std::__1::__value_type<qtl::store::path, std::__1::optional<std::__1::vector<qtl::store::splits, std::__1::allocator<qtl::store::splits> > > >, void *> *, long> >]
    friend std::ostream &operator<<(std::ostream &os, const T &obj)

*/
#else
  qtl::store::dumpconfluence();
#endif

//qtl::store::operator<<(std::cerr << "confluence:", qtl::store::dumpconfluence());
//qtl::operator<<(std::cerr << "confluence:", qtl::store::dumpconfluence());
#if 0
operator<<(std::cerr << "confluence:", qtl::store::dumpconfluence());
/*
./qtl/store.h:3342:1: error: no matching function for call to 'operator<<
 */

#endif
    TRACE( qtl::store::dumpsharedmap(); )    

//  std::cerr << "done\n";
operator<<(std::cerr, "done\n");
}
#endif
#endif
