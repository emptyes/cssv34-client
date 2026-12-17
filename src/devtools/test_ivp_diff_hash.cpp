// Check the old contact list used by IVP when it rechecks nearby objects.
#include <cstdio>
#include <cstdlib>
#include <utility>

#define CHECK( expr ) do { if ( !(expr) ) { std::fprintf( stderr, "line %d: %s\n", __LINE__, #expr ); std::abort(); } } while ( 0 )

// Supply the allocator and assertions normally provided by the IVP headers.
enum IVP_BOOL { IVP_FALSE, IVP_TRUE };
#define IVP_ASSERT( expr ) CHECK( expr )
#define p_malloc std::malloc
#define P_FREE std::free
#include "../ivp/ivp_utility/ivu_diff_hash.hxx"

struct Pair
{
	int a, b;
};

struct PairList
{
	Pair *pairs[4];
	int count;

	int len() const { return count; }
	Pair *element_at( int i ) const { CHECK( i >= 0 && i < count ); return pairs[i]; }
	void swap_elems( int i, int j ) { std::swap( pairs[i], pairs[j] ); }
};

struct Compare
{
	static int calc_hash_index( int *other ) { return *other; }
	static int calc_hash_index( Pair *pair, int *reference )
	{
		return pair->a == *reference ? pair->b : pair->a;
	}
	static bool are_equal( Pair *pair, int *other ) { return pair->a == *other || pair->b == *other; }
};

using PairHash = IVP_Diff_Hash<Compare, PairList, Pair, int>;

static void CheckPairs( int capacity )
{
	// Three keys collide in the last slot and wrap around, even after growth.
	int reference = 1;
	Pair a{ 1, 15 }, b{ 31, 1 }, c{ 1, 47 }, d{ 6, 1 };
	PairList list = { { &a, &b, &c, &d }, 4 };
	alignas(int) short buffer[8];
	PairHash hash( &list, buffer, capacity, &reference );
	CHECK( ( hash.hash_to_vector_index != buffer ) == ( capacity <= list.len() ) );
	CHECK( hash.n_found_objects == 0 );

	int first = 47, missing = 63, second = 15;
	CHECK( hash.check_element( &first, &reference ) == &c );
	CHECK( !hash.check_element( &missing, &reference ) && hash.n_found_objects == 1 );
	// The first match displaced a. Its index must still resolve to a.
	CHECK( hash.check_element( &second, &reference ) == &a );
	CHECK( hash.n_found_objects == 2 );
	CHECK( list.element_at( 0 ) == &c && list.element_at( 1 ) == &a );
	// The caller deletes the unmatched tail backwards, d then b.
	CHECK( list.element_at( 3 ) == &d && list.element_at( 2 ) == &b );

	int third = 6, fourth = 31;
	CHECK( hash.check_element( &third, &reference ) == &d );
	CHECK( hash.check_element( &fourth, &reference ) == &b );
	CHECK( hash.n_found_objects == list.len() );
	CHECK( list.element_at( 2 ) == &d && list.element_at( 3 ) == &b );
}

int main()
{
	PairList empty = {};
	alignas(int) short buffer[2];
	PairHash hash( &empty, buffer, 2, nullptr );
	int key = 7;
	CHECK( hash.hash_to_vector_index == buffer && !hash.check_element( &key, nullptr ) );
	CHECK( !hash.n_found_objects && !empty.len() );

	CheckPairs( 8 );
	CheckPairs( 4 );
	CheckPairs( 2 );
	std::puts( "IVP diff hash: empty list, collisions, growth, matched order and removal tail OK" );
}
