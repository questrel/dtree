#include "expr.h"
#include "store.h"
#define BOOST_NSPIRIT_X3_DEBUG
#include <boost/spirit/home/x3.hpp>
#include <boost/spirit/home/x3/binary/binary.hpp>
#include <boost/spirit/home/x3/directive/repeat.hpp>
#include <boost/spirit/include/support_utree.hpp>
#if 1
// https://stackoverflow.com/questions/18158376/getting-boostspiritqi-to-use-stl-containers
#include <boost/fusion/adapted/std_tuple.hpp>
#include <boost/fusion/include/std_tuple.hpp>
#include <boost/fusion/adapted/std_pair.hpp>
#include <boost/fusion/include/std_pair.hpp>
#include <boost/fusion/adapted/boost_tuple.hpp>
#include <boost/fusion/include/boost_tuple.hpp>
#endif
#include <boost/range/adaptor/reversed.hpp>
#include <boost/optional/optional_io.hpp>

namespace qtl{
  namespace x3 = boost::spirit::x3;
  using x3::int_;
  using x3::long_;
  using x3::char_;
  using x3::lit;
  using x3::double_;
  using x3::bin;
  using x3::hex;
  using x3::oct;
  using x3::raw;
  using x3::lexeme;
  using x3::attr;
  using x3::omit;
  using x3::repeat;
  using x3::string;
  using x3::alpha;
  using x3::alnum;
  using x3::no_case;

  using boost::fusion::at_c;


#if 0
inline static std::map<std::string,expr> dictionary={
                                              {"col0",expr(op::column,"0"s)},
                                              {"col1",expr(op::column,"1"s)},
    					      {"col2",expr(op::column,"2"s)},
					      {"col3",expr(op::column,"3"s)},
					      {"col4",expr(op::column,"4"s)},
					      {"col5",expr(op::column,"5"s)},
					      {"col6",expr(op::column,"6"s)},
					      {"col7",expr(op::column,"7"s)},
					      {"col8",expr(op::column,"8"s)},
					      {"col9",expr(op::column,"9"s)},
};
#endif
using  namespace qtl::literals;
  inline static std::map<std::string,std::map<std::string,qtl::interval>> valtab{
    {"",
     {
     {"TRUE",qtl::interval(kleen::T)},
     {"FALSE",qtl::interval(kleen::F)},
     {"MAYBE",qtl::interval(kleen::U)},
     }
    },
  };
  inline static std::map<std::string,std::map<std::string,expr>> symtab={
  {"",
   {
         {"col0",0_column},
         {"col1",1_column},
         {"col2",2_column},
         {"col3",3_column},
         {"col4",4_column},
         {"col5",5_column},
         {"col6",6_column},
         {"col7",7_column},
         {"col8",8_column},
         {"col9",9_column},
   }
  },
 };
 inline static std::string sep(".");
  
#define as_string( p ) 	( x3::rule<struct as_string, std::string>{}= ( raw[ p ] [ to_string ] ) )
//#define copy_expr( p ) 	( x3::rule<struct _, qtl::expr>{}= ( p [ copy_attr ] ) )
#define copy_expr( p ) 	( p [ copy_attr ] )
#define TYPENAME(t) boost::core::demangle(std::string(typeid(t).name()).c_str())

 // The names a statement on table `t` can see: the table's own, then global
 // ones. Within a namespace an alias comes before a variable of the same name;
 // a variable appears as a literal, so bind() resolves both.
 static inline std::map<std::string,expr> names_for(const std::string &t){
   std::map<std::string,expr> names;
   for( const std::string &ns : {t, std::string()} ){
     if( auto a=symtab.find(ns); a!=symtab.end() ){
       names.insert(a->second.begin(), a->second.end()); // keeps the earlier entry
     }
     if( auto v=valtab.find(ns); v!=valtab.end() ){
       for( auto const &x : v->second ){
         names.emplace(x.first, qtl::expr(qtl::operation(op::lit, x.second)));
       }
     }
   }
   return names;
 }

 static auto const assignment_rule=x3::rule<struct assignment, std::pair<std::string,qtl::expr>>{}=
    (name_rule >> lit("=") >> expr_rule)
  [ ([](auto& ctx){
	 NOTRACE( std::cerr << "assignment_rule " << __LINE__ << "\n"; )
	 NOTRACE( std::cout << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cout << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
	 _val(ctx).first  = at_c<0>( _attr(ctx) );
	 _val(ctx).second = at_c<1>( _attr(ctx) );
      })]
;
static auto const assignment_list=
  ( assignment_rule % ',') 
  [ ([](auto& ctx){
#if 0
	 TRACE( std::cerr << "assignment_list " << __LINE__ << "\n"; )
	 TRACE( std::cerr << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 TRACE( std::cerr << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )

         TRACE( qtl::cerr << valtab << '\n'; )

	 for( auto x:_attr(ctx) ){
	   std::cerr << "{" << x.first << ", (" << x.second << " = " << x.second.bind(dict).eval(valtab) << ") }" << '\n';
	   valtab[x.first]=x.second.bind(dict).eval(valtab);
         }
         TRACE( qtl::cerr << valtab << '\n'; )
#else
	   _val(ctx) = _attr(ctx);
#endif
      })]
  ;
 static auto const set_clause=
   (
   (no_case[lit("SET")] > assignment_list )
   >> -( no_case[lit("INTO")|lit("USING")|lit("FROM")|lit("NAMESPACE")] > name_rule)
    )
     [ ([](auto& ctx){
	 NOTRACE( std::cerr << "set_clause " << __LINE__ << "\n"; )
	 NOTRACE( std::cerr << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cerr << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
	   std::string prefix="";
	 NOTRACE( std::cerr << "type(at_c<0>( _attr(ctx) )) " << qtl::type_name< decltype( at_c<0>( _attr(ctx) ) )>()  << "\n"; )
   	 NOTRACE( std::cerr << "type(at_c<1>( _attr(ctx) )) " << qtl::type_name< decltype( at_c<1>( _attr(ctx) ) )>()  << "\n"; )
	 NOTRACE( std::cerr << "at_c<1>( _attr(ctx) ) " << at_c<1>( _attr(ctx) )  << "\n"; )
	 NOTRACE( std::cerr << "type(*at_c<1>( _attr(ctx) )) " << qtl::type_name< decltype( *at_c<1>( _attr(ctx) ) )>()  << "\n"; )
	   //NOTRACE( std::cerr << "type( (*at_c<1>( _attr(ctx) )).identifier " << qtl::type_name< decltype( (*at_c<1>( _attr(ctx) )).identifier )>()  << "\n"; )
	   //NOTRACE( std::cerr << "(*at_c<1>( _attr(ctx) )).identifier;" << (*at_c<1>( _attr(ctx) )).identifier << "\n"; )
	   //NOTRACE( std::cerr << "*(*at_c<1>( _attr(ctx) )).identifier;" << *(*at_c<1>( _attr(ctx) )).identifier << "\n"; )
         NOTRACE( qtl::cerr << valtab << '\n'; )
	   std::cout << "SET "; 
         if(  at_c<1>( _attr(ctx) ) ){
	   prefix = *at_c<1>( _attr(ctx) );
	    std::cout << "USING " << prefix<< "\n";
	 }
	 for( auto x:at_c<0>(_attr(ctx)) ){
           qtl::cout << x.first << " = " << x.second.stringify() << "\n";;
	   auto v=x.second.bind(names_for(prefix)).eval();
	   valtab[prefix][x.first]=v;
	   if( !prefix.empty() ){
	     valtab[""][prefix + sep + x.first]=v;
	   }else if( auto f=x.first.find(sep); f>0 && f < x.first.size()-sep.size() ){
	     valtab[x.first.substr(0,f)][x.first.substr(f+sep.size())]=v;
           }
         }
         TRACE( qtl::cerr << valtab << '\n'; )
	   })]

;
#if 0
static auto const alias_list=
  ( assignment_rule % ',') 
#if 0
  [ ([](auto& ctx){
	 NOTRACE( std::cerr << "alias_list " << __LINE__ << "\n"; )
	 NOTRACE( std::cerr << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cerr << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
         TRACE( qtl::cerr << "aliases=" << dictionary << '\n'; )
	 for( auto x:_attr(ctx) ){
	   std::cerr << "{" << x.first << " = " << x.second << "}" << '\n';
	   dictionary[x.first]=x.second;
         }
         TRACE( qtl::cerr << "aliases=" << dictionary << '\n'; )
      })]
#endif
  ;
#endif
 static auto const alias_clause=
     (
     (no_case[lit("ALIAS")] > assignment_list )
     >> -( no_case[lit("INTO")|lit("USING")|lit("FROM")|lit("NAMESPACE")] > name_rule)
     )
     [ ([](auto& ctx){
	 NOTRACE( std::cerr << "alias_clause " << __LINE__ << "\n"; )
         NOTRACE( qtl::cerr << "aliases=" << symtab << '\n'; )
	 NOTRACE( std::cerr << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cerr << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
	   std::string prefix="";
	 NOTRACE( std::cerr << "type(at_c<0>( _attr(ctx) )) " << qtl::type_name< decltype( at_c<0>( _attr(ctx) ) )>()  << "\n"; )
   	 NOTRACE( std::cerr << "type(at_c<1>( _attr(ctx) )) " << qtl::type_name< decltype( at_c<1>( _attr(ctx) ) )>()  << "\n"; )
	 NOTRACE( std::cerr << "at_c<1>( _attr(ctx) ) " << at_c<1>( _attr(ctx) )  << "\n"; )
	 NOTRACE( std::cerr << "type(*at_c<1>( _attr(ctx) )) " << qtl::type_name< decltype( *at_c<1>( _attr(ctx) ) )>()  << "\n"; )
	   //NOTRACE( std::cerr << "type( (*at_c<1>( _attr(ctx) )).identifier " << qtl::type_name< decltype( (*at_c<1>( _attr(ctx) )).identifier )>()  << "\n"; )
	   //NOTRACE( std::cerr << "(*at_c<1>( _attr(ctx) )).identifier;" << (*at_c<1>( _attr(ctx) )).identifier << "\n"; )
	 NOTRACE( std::cerr << "*(*at_c<1>( _attr(ctx) )).identifier;" << *(*at_c<1>( _attr(ctx) )).identifier << "\n"; )
	 std::cout << "ALIAS ";
         if(  at_c<1>( _attr(ctx) ) ){
	   prefix=*at_c<1>( _attr(ctx) );
	   std::cout << "USING " << prefix << '\n';
	 }
	 for( auto x:at_c<0>(_attr(ctx)) ){
	   std::cout << x.first << " = "  << x.second.stringify() << "\n";
	   qtl::expr bound=x.second.bind(names_for(prefix));
	   symtab[prefix][x.first]=bound;
	   if( !prefix.empty() ){
	     symtab[""][prefix + sep + x.first]=bound;
	   }else if( auto f=x.first.find(sep); f>0 && f < x.first.size()-sep.size() ){
	     symtab[x.first.substr(0,f)][x.first.substr(f+sep.size())]=bound;
           }
         }
	 TRACE( qtl::cerr << "aliases=" << symtab << '\n'; )
   })]
	;

static inline std::map<std::string,bool> is_numeric={
	{"double"s,true},
	{"varchare"s,false},
};

static auto const create_table_clause=
  (
    no_case[ lit("CREATE") > lit ("TABLE") ]
    >
    name_rule
    >
   '('
    >
    (
	(
	  name_rule
	  >>
	  name_rule
	  >>
	  *expr_rule
	)
	%
        ','
    )
    >
    ')' 
  )
  [ ([](auto& ctx){
       	 NOTRACE( std::cerr << "create_clause" << __LINE__ << "\n"; )
	 NOTRACE( std::cout << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cout << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
         NOTRACE( std::cout << "type(at_c<0>): " << qtl::type_name<decltype( at_c<0>( _attr(ctx) ) )>() << '\n'; );
         NOTRACE( std::cout << "type(at_c<1>): " << qtl::type_name<decltype( at_c<1>( _attr(ctx) ) )>() << '\n'; );

	 std::cout << "CREATE TABLE ";
	 std::string prefix = at_c<0>(_attr(ctx) );
	 std::cout << prefix << '\n';
	 std::vector<qtl::expr> v;
	 int col=0;
	 for( auto a: at_c<1>( _attr(ctx) ) ){
           ++col;
	   NOTRACE( std::cout << "type(a): " << qtl::type_name<decltype(a)>() << "\n";) 
	   auto x=at_c<0>(a);
	   auto y=at_c<1>(a);
	   NOTRACE( std::cout << "type(x): " << qtl::type_name<decltype(x)>() << "\n"; )
    	   NOTRACE( std::cout << "type(x): " << qtl::type_name<decltype(y)>() << "\n";) 
	     qtl::cout << "ALIAS " << prefix << "." << x << " = column(" << col << ")" << '\n';
	   auto e=qtl::expr(op::column,std::to_string(col));
	   symtab[prefix][x] = e;
	   symtab[""][prefix + sep + x] = e;
	   if( is_numeric[y] ){
	     e=qtl::expr(qtl::operation(op::function,"NUMERIC_TO_STRING"s), {e});
	   }
	   v.push_back(e);
	 }
	 auto e=qtl::expr(qtl::operation(op::function,"PRINT"s), v);
	 symtab[prefix]["*"s] = e;
	 TRACE( qtl::cout << symtab << '\n'; );
  })]
;
static inline qtl::store file;

static auto const insert_clause=
  (no_case[ lit("INSERT") > lit("INTO") ] > name_rule >> -no_case[ lit("VALUES")] >> -lit("(") >> list_rule > -lit(')') )
  [ ([](auto& ctx){
	 TRACE( std::cerr << "insert_clause" << __LINE__ << "\n"; )
	 NOTRACE( std::cout << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cout << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
         using boost::fusion::at_c;
         NOTRACE( std::cout << "type(at_c<0>): " << qtl::type_name<decltype( at_c<0>( _attr(ctx) ) )>() << '\n'; );
         NOTRACE( std::cout << "type(at_c<1>): " << qtl::type_name<decltype( at_c<1>( _attr(ctx) ) )>() << '\n'; );
	 std::cout << "INSERT ";
	 auto into= at_c<0>( _attr(ctx) );
	 std::cout <<  "INTO " << into << '\n';
	 std::vector<lex::string> v;
	 bool ranged=false;
	 for( auto x: at_c<1>( _attr(ctx) ) ){
	   std::cout <<  x  << '\n';
           auto y=x.bind(names_for(into)).eval();
	   TRACE( std::cout <<  y  << '\n'; );
	   // a row holds single values: a wider range (or all values) is refused
	   if( !y.is_null() && !y.is_point() ){ ranged=true; }
           v.push_back(y.l().value().raw());
         }
	 NOTRACE( std::cout << v << '\n'; )
	 if( ranged ){
	   std::cout << "error: a range cannot be stored; nothing inserted\n";
	 }else{
	   file[ into ]=v;
	 }
	 NOTRACE( std::cout << file << '\n'; );
      })]
  ;

 static auto const where_clause=
   (no_case[lit("WHERE")] > expr_rule)
;

static auto const select_clause=
  //  (  (lit("SELECT") >> (list_rule | (lit("*")>>attr('*')) ) ) >>  lit("FROM") >> id_rule >> -where_clause  )
  //  (lit("SELECT") > (list_rule | string("*") ) >> lit("FROM") >> id_rule >> -where_clause)
  (no_case[lit("SELECT")] > (string("*") | list_rule) >> no_case[lit("FROM")] >> name_rule >> -where_clause)
  [ ([](auto& ctx){
	 TRACE( std::cerr << "select_clause" << __LINE__ << "\n"; )
	 NOTRACE( std::cout << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cout << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
         using boost::fusion::at_c;
         NOTRACE( std::cout << "type(at_c<0>): " << qtl::type_name<decltype( at_c<0>( _attr(ctx) ) )>() << '\n'; );
         NOTRACE( std::cout << "type(at_c<1>): " << qtl::type_name<decltype( at_c<1>( _attr(ctx) ) )>() << '\n'; );
         //TRACE( std::cout << "type(at_c<2>): " << qtl::type_name<decltype( at_c<2>( _attr(ctx) ) )>() << '\n'; );
	 NOTRACE( std::cout << "which: " << at_c<0>( _attr(ctx)).which() << '\n'; )
	 std::cout << "SELECT ";

	 if( at_c<0>( _attr(ctx)).which() == 0 ){ // *
	   std::cout << "*\n";
	 }else{ //list_rule
	     for( auto x: boost::get<std::vector<qtl::expr>>( at_c<0>(_attr(ctx)) ) ){
	       std::cout << x.stringify() << '\n';
             }
         }

	 std::string from = at_c<1>( _attr(ctx) );
	 std::cout << "FROM "  << from << "\n";

         if(  at_c<2>( _attr(ctx) ) ){
	   std::cout << "WHERE " << at_c<2>( _attr(ctx) )->stringify() <<'\n';
         }
	 NOTRACE( std::cout << file << '\n'; );
         auto v = at_c<2>(_attr(ctx))
             ? file[from][at_c<2>(_attr(ctx))->bind(names_for(from))]
             : file[from];
	 TRACE(std::cout << v.predicate << '\n'; )
	 for( auto r:v ){
	   NOTRACE( continue; /* profile just the query with no output */)
	    NOTRACE( std::cout << __LINE__ << "\n"; )
	    if( at_c<0>( _attr(ctx)).which() == 0 ){
	      if( auto s0=symtab.find(from); s0 != symtab.end() && s0->second.find("*") != s0->second.end() ) {
                auto p=path()+r;
	        s0->second["*"s].eval({},p);
	      }else{
	        int i=0;
	        for( auto x:r ){
		  if( i>1 ){ std::cout << ", "; }
		  if( i!=0 ){ std::cout << x; }
		  ++i;
                }
	      }
	    }else{
	      auto p=path()+r;
	      NOTRACE( std::cout << p << '\n');
	      for( auto e: boost::get<std::vector<qtl::expr>>( at_c<0>(_attr(ctx)) ) ){
	        std::cout << e.bind(names_for(from)).eval({},p)  << ',';
              }
            }
           std::cout << '\n';
         }

	 NOTRACE( std::cout << file << '\n'; );
      })]
  ;
static auto const delete_clause=
  (no_case[lit("DELETE") > lit("FROM")]> name_rule >> -where_clause)
  [ ([](auto& ctx){
	 TRACE( std::cerr << "delete_clause" << __LINE__ << "\n"; )
	 NOTRACE( std::cout << "type(_val): " << qtl::type_name<decltype(_val(ctx))>() << "\n"; )
	 NOTRACE( std::cout << "type(_attr): " << qtl::type_name<decltype(_attr(ctx))>() << "\n"; )
         using boost::fusion::at_c;
         NOTRACE( std::cout << "type(at_c<0>): " << qtl::type_name<decltype( at_c<0>( _attr(ctx) ) )>() << '\n'; );
         NOTRACE( std::cout << "type(at_c<1>): " << qtl::type_name<decltype( at_c<1>( _attr(ctx) ) )>() << '\n'; );

         std::cout << "DELETE ";
	 std::string from = at_c<0>( _attr(ctx) );
	 std::cout <<  "FROM " << from << '\n';
	 if( at_c<1>(_attr(ctx)) ){
	   std::cout <<  "WHERE " << at_c<1>( _attr(ctx) )->stringify() << '\n';
	 }
	 // Delete exactly the rows a SELECT with the same WHERE returns: a row for
	 // which the condition is unknown stays.
	 auto v = at_c<1>(_attr(ctx))
	     ? file[from][at_c<1>(_attr(ctx))->bind(names_for(from))]
	     : file[from];
	 std::vector<qtl::row> del; // collected first: deleting changes the store
	 for( auto r:v ){ del.push_back(r); }
	 for( auto const &d:del ){
	   file[std::vector<lex::scalar>(d.begin(), d.end())]=nullptr;
	 }
	   NOTRACE( std::cout << file << '\n'; );
      })]
  ;

 static auto const sql_rule=
   ( (select_clause | set_clause | alias_clause | insert_clause | delete_clause | create_table_clause) > (lit(";")|x3::eoi) )
   ;

} // end namespace qtl

#if __INCLUDE_LEVEL__ + !defined __INCLUDE_LEVEL__ < 1+defined TEST_H
#if 0
#include "display_attribute_type.hpp"
#else
namespace tools
{
  namespace spirit = boost::spirit;

  template <typename Expr, typename Iterator = spirit::unused_type>
    struct attribute_of_parser
    {
      typedef typename spirit::result_of::compile<
      spirit::qi::domain, Expr
        >::type parser_expression_type;

      typedef typename spirit::traits::attribute_of<
      parser_expression_type, spirit::unused_type, Iterator
        >::type type;
    };

    template <typename T>
      void display_attribute_of_parser(T const &) 
      {
        // Report invalid expression error as early as possible.
        // If you got an error_invalid_expression error message here,
        // then the expression (expr) is not a valid spirit qi expression.
        BOOST_SPIRIT_ASSERT_MATCH(spirit::qi::domain, T);

        typedef typename attribute_of_parser<T>::type type;
	//	std::cout << typeid(type).name() << std::endl;
		std::cout << typeid(type).name() ;
		std::cout << '\n';
      }

    template <typename T>
      void display_attribute_of_parser(std::ostream& os, T const &) 
      {
        // Report invalid expression error as early as possible.
        // If you got an error_invalid_expression error message here,
        // then the expression (expr) is not a valid spirit qi expression.
        BOOST_SPIRIT_ASSERT_MATCH(spirit::qi::domain, T);

        typedef typename attribute_of_parser<T>::type type;
        os << typeid(type).name() << /*std::endl*/ '\n';
      }
}
#endif
#if 0
 void parse_test(const std::string &s){
   namespace x3 = boost::spirit::x3;

     //        std::tuple<std::string,int> result;
     //     boost::fusion::deque<double, int> result;
	     //	   TRACE( std::cerr << "type(atom_rule)=" <<   qtl::type_name<decltype(atom_rule)>() << "\n"; )
	   qtl::expr result;
	  try{
	    auto b=s.begin();

	    //	    std::cout <<  qtl::type_name<decltype(b)>() << "\n"; 
	    while( b!=e ){

	     boost::spirit::x3::ascii::space_type space;
#if 0
 static auto const sql_rule =expr_rule_t{}=
   expr_rule;
	     auto p=phrase_parse( b,e, sql_rule,space,result );
#else
	     TRACE( std::cout << __LINE__ << '\n'; )
	       auto p=phrase_parse( b,e, sql_rule,space/*,result*/ );
#endif
       // std::cout << "type(result): " << qtl::type_name<decltype(result)>() << "\n";
       //      std::cout << "at<0>" << boost::fusion::at_c<0>(result) << "\n";
      //         std::cout << "at<1>" << boost::fusion::at_c<1>(result) << "\n";
       //		      TRACE( std::cerr << p << "," << "{" << std::get<0>(result) << "," << std::get<1>(result) << "}" << '\n'; )
  	      if( !p ){ break; }
	      //	       std::cout << "result: " << result << '\n';
	      //               std::cout << result.stringify() << std::endl;
	      //               std::cout << result.eval({{"a",1},{"b",2},{"c",3}}) << std::endl;
              //   std::cout << '\n' << std::endl;
	    }
	    if( b!=e ){
	      std::cout << "parse ended at " << std::string(b,e) << '\n';
            }
	  }

	  catch (x3::expectation_failure<std::string::const_iterator> const& e) 
	    { 
	      std::cout << "expectation_failure: " << e.what() << " : " << e.which() << " : " << *e.where() << std::endl; 
	      std::cout << "Expected: " << e.which() << " at '" << std::string(e.where(), s.end()) << "'\n";
	      //	      std::cout << "expected: "; print_info(x.what_);
	      //	      std::cout << "got: \"" << std::string(x.first, x.last) << '"' << std::endl;
	    } 
	  std::cout << '\n';
  }
#elif 0
namespace qtl{
} // end namespace qtl
using qtl::parse_test;
#else
void parse_test(const std::string &s){
   namespace x3 = boost::spirit::x3;
   using qtl::start_rule;
     //        std::tuple<std::string,int> result;
     //     boost::fusion::deque<double, int> result;
	     //	   TRACE( std::cerr << "type(atom_rule)=" <<   qtl::type_name<decltype(atom_rule)>() << "\n"; )
	   qtl::expr result;
	  try{
	    auto b=s.begin();
	    auto e=s.end();
	    //	    std::cout <<  qtl::type_name<decltype(b)>() << "\n"; 
	    while( b!=e ){

	     boost::spirit::x3::ascii::space_type space;
#if 0
      TRACE( std::cout << __LINE__ << '\n'; )
		static auto const sql_rule =qtl::assignment_list;
       //       /usr/local/include/boost/spirit/home/x3/nonterminal/rule.hpp:32:9: error: static_assert failed due to requirement '!is_same<decltype(get<expr_rule>(context)), unused_type>::value' "BOOST_SPIRIT_DEFINE undefined for this rule."
       auto p=phrase_parse( b,e, sql_rule,space/*,result*/ );
#else
      NOTRACE( std::cout << __LINE__ << '\n'; )
       auto p=phrase_parse( b,e, qtl::sql_rule,space/*,result*/ );
#endif
       // std::cout << "type(result): " << qtl::type_name<decltype(result)>() << "\n";
       //      std::cout << "at<0>" << boost::fusion::at_c<0>(result) << "\n";
      //         std::cout << "at<1>" << boost::fusion::at_c<1>(result) << "\n";
       //		      TRACE( std::cerr << p << "," << "{" << std::get<0>(result) << "," << std::get<1>(result) << "}" << '\n'; )
  	      if( !p ){ break; }
	      //	       std::cout << "result: " << result << '\n';	  
    //               std::cout << result.stringify() << std::endl;
	      //               std::cout << result.eval({{"a",1},{"b",2},{"c",3}}) << std::endl;
	      std::cout << '\n' /*<< std::endl*/; // error: multiple overloads of 'tuple' instantiate to the same signature 'void ()'
	    }
	    if( b!=e ){
	      std::cout << "parse ended at " << std::string(b,e) << '\n';
            }
	    //	    for( auto x:qtl::file ){
	    //               std::cout << x << "\n";
	    //            }
	  }

	  catch (x3::expectation_failure<std::string::const_iterator> const& e) 
	    { 
	      std::cout << "expectation_failure: " << e.what() << " : " << e.which() << " : " << *e.where() << /*std::endl*/ '\n';
	      std::cout << "Expected: " << e.which() << " at '" << std::string(e.where(), s.end()) << "'\n";
	      //	      std::cout << "expected: "; print_info(x.what_);
	      //	      std::cout << "got: \"" << std::string(x.first, x.last) << '"' << std::endl;
	    } 
	  std::cout << '\n';
  }

#endif
// Asserted statement tests. Run before the database file is loaded; they leave
// no rows or names behind.
static void statement_tests(){
  const auto symtab0=qtl::symtab;
  const auto valtab0=qtl::valtab;
  int failures=0;
  // run statements; return what the LAST one printed after its echo
  auto run=[](const std::vector<std::string> &stmts){
    std::ostringstream out;
    auto *old=std::cout.rdbuf(out.rdbuf());
    for( auto const &s:stmts ){ out.str(""); parse_test(s+"\n"); }
    std::cout.rdbuf(old);
    return out.str();
  };
  auto count=[](const std::string &hay,const std::string &needle){
    int n=0;
    for( auto i=hay.find(needle); i!=std::string::npos; i=hay.find(needle,i+needle.size()) ){ ++n; }
    return n;
  };
  auto expect=[&](const char *what,const std::string &out,const std::string &needle,int n){
    if( count(out,needle)!=n ){
      ++failures;
      std::cerr << "statement test FAIL (" << what << "): want " << n << " of " << needle << " in:\n" << out << '\n';
    }
  };
  // a store with no rows at all (nothing has been loaded or inserted yet)
  expect("empty store SELECT", run({"SELECT * FROM s0;"}), "_s", 0);
  expect("empty store SELECT WHERE", run({"SELECT col1 FROM s0 WHERE col1 == 'x';"}), "_s,", 0);
  run({"DELETE FROM s0;","DELETE FROM s0 WHERE col1 == 'x';"});
  // ... and querying must leave nothing behind that save() cannot write
  for( auto const &x : *qtl::store::root.m ){
    if( !x.second ){ ++failures; std::cerr << "statement test FAIL: a query left a null index entry\n"; }
  }
  // DELETE removes exactly what SELECT with the same WHERE returns
  run({"INSERT INTO s1 VALUES 'keep';","DELETE FROM s1 WHERE column(9) < 1;"});
  expect("unknown WHERE deletes nothing", run({"SELECT * FROM s1;"}), "\"keep\"", 1);
  // col0..col9 work in statements
  run({"INSERT INTO s2 VALUES 'aa','x';","INSERT INTO s2 VALUES 'bb','y';"});
  auto out=run({"SELECT col2 FROM s2 WHERE col1 == 'aa';"});
  expect("colN", out, "\"x\"_s,", 1);
  expect("colN excludes", out, "\"y\"_s,", 0);
  // TRUE, FALSE
  expect("TRUE", run({"SELECT col1 FROM s2 WHERE TRUE;"}), "\"aa\"_s,", 1);
  expect("FALSE", run({"SELECT col1 FROM s2 WHERE FALSE;"}), "\"aa\"_s,", 0);
  // global variables are visible to INSERT and WHERE; the table's own win
  run({"SET v='global';","INSERT INTO s3 VALUES v;","SET v='own' INTO s4;","INSERT INTO s4 VALUES v;"});
  expect("global SET in INSERT", run({"SELECT * FROM s3;"}), "\"global\"", 1);
  expect("table SET wins", run({"SELECT * FROM s4;"}), "\"own\"", 1);
  expect("global SET in WHERE", run({"SELECT col1 FROM s3 WHERE col1 == v;"}), "\"global\"_s,", 1);
  // t.name, and an alias built from colN
  run({"CREATE TABLE s5 ( k varchare );","INSERT INTO s5 VALUES 'qq';"});
  expect("t.name", run({"SELECT s5.k FROM s5;"}), "\"qq\"_s,", 1);
  run({"ALIAS al = col1 INTO s5;"});
  expect("alias of colN", run({"SELECT al FROM s5 WHERE al == 'qq';"}), "\"qq\"_s,", 1);
  run({"DELETE FROM s5 WHERE col1 == 'qq';"});
  expect("delete by colN", run({"SELECT col1 FROM s5;"}), "\"qq\"", 0);

  // a string with a NUL byte is one value
  run({"INSERT INTO s8 VALUES 'a\\0b';"});
  expect("NUL in a selected string", run({"SELECT * FROM s8;"}), "\"a\\0b\"", 1);
  run({"DELETE FROM s8 WHERE col1 == 'a\\0b';"});
  expect("delete by a string with a NUL", run({"SELECT * FROM s8;"}), "_s", 0);
  // a row holds single values: a wider range is refused, a one-point range is its value
  run({"INSERT INTO s6 VALUES 5<x::x<9;"});
  run({"INSERT INTO s6 VALUES 'a', x::x<9;"});
  run({"INSERT INTO s6 VALUES 1/0;"});
  expect("ranges are not stored", run({"SELECT * FROM s6;"}), "_s", 0);
  run({"INSERT INTO s7 VALUES x::x=='one';"});
  run({"INSERT INTO s7 VALUES '';"});
  expect("a point is stored", run({"SELECT * FROM s7;"}), "\"one\"", 1);
  expect("the empty string is stored", run({"SELECT * FROM s7;"}), "\"\"_s", 1);

  qtl::store::root.clear();
  qtl::symtab=symtab0;
  qtl::valtab=valtab0;
  assert(failures==0);
  std::cerr << "statement tests PASSED\n";
}
int main(int argc, char *argv[]){
  statement_tests();
if( argc==1 || argv [1][0] == '<' ){
  std::ifstream in;
  std::streambuf *cinbuf;
  if( argc>1 && argv[1][0] == '<' ){
    in = std::ifstream(argv[1][1]?argv[1]+1:argv[2]);
    cinbuf = std::cin.rdbuf(); 
    std::cin.rdbuf(in.rdbuf()); //redirect std::cin
  }
  qtl::file.get("sql.dat");
  int tellg=0; 
 std::string i;
 while( std::cin.good() /* && tellg<1000*/ ){
   std::getline(std::cin, i);
   TRACE( std::cout << i << '\n'; )
     i += '\n';
   parse_test(i);
   //   qtl::store::root.save("sql.test.dat");
  }
 qtl::file.save("sql.dat");
  std::cout << "test passed\n";
  //  qtl::dictionary.clear();
  qtl::valtab.clear();
  exit(0);
 }
 if( std::strcmp(argv[1],"dict")==0 ){
   //std::cout << "\"++\"\n";
   //std::cout << "\"--\"\n";
   exit(0);
 }
 // std::cout << "SET a=1,b=2,c=a+b;\n";
 // std::cout << "SELECT a,b FROM table WHERE x<3\n";
 // std::cout << " INSERT INTO  bar VALUES 1,2,3,'foo' ; SET a=1,b=2; DELETE FROM table WHERE a==b;  SELECT * FROM X ;\n";
  std::cout << "INSERT INTO  bar VALUES 3,2,1,'foo' ; "
            << "SET a=1,b=2,c=a+b; "
            << "INSERT INTO  bar VALUES a,b,c,'abc' ; "
            << "INSERT INTO  bar VALUES 2,4,8,'del' ; "
            << " SELECT col1+col2, col4  FROM bar WHERE col1+col2<=col3 ;"
            << "DELETE  FROM bar WHERE col4='del' ;"
            << " SELECT col1+col2, col4  FROM bar WHERE col1+col2<=col3 ;"
            << "\n";

 }
#endif

