// Exercise the client's v34 reply routing without opening sockets.
#include <cstdio>
#include <cstdlib>
#include "../engine/clienthandshake.h"

#define CHECK( expr ) do { if ( !(expr) ) { std::fprintf( stderr, "line %d: %s\n", __LINE__, #expr ); std::abort(); } } while ( 0 )

int main()
{
	const netadr_t server( 0xc0000201, 27015 );
	const netadr_t nextPort( 0xc0000201, 27016 );
	const netadr_t nextHost( 0xc0000202, 27015 );
	const netadr_t localhost( 0x7f000001, 27015 );
	netadr_t loopback;
	loopback.SetType( NA_LOOPBACK );

	CClientHandshake h;
	CHECK( !h.HasPeer() && !h.Matches( server ) && !h.Matches( loopback ) );
	CHECK( !h.AwaitingChallenge() && !h.SentConnect() );

	h.RequestChallenge( server );
	CHECK( h.Peer() == server && h.Matches( server ) );
	CHECK( !h.Matches( nextPort ) && !h.Matches( nextHost ) && !h.Matches( loopback ) );
	CHECK( h.AwaitingChallenge() && !h.SentConnect() );
	h.MarkConnectSent();
	CHECK( !h.AwaitingChallenge() && h.SentConnect() );

	// An accept may arrive just after the timer requested another challenge.
	h.RequestChallenge( server );
	CHECK( h.AwaitingChallenge() && h.SentConnect() );
	h.MarkConnectSent();
	CHECK( !h.AwaitingChallenge() && h.SentConnect() );

	// A resolved address change invalidates the previous acceptance.
	h.RequestChallenge( nextHost );
	CHECK( !h.Matches( server ) && h.Matches( nextHost ) && !h.SentConnect() );
	h.MarkConnectSent();
	h.RequestChallenge( nextPort );
	CHECK( !h.Matches( nextHost ) && !h.Matches( server ) && h.Matches( nextPort ) );
	CHECK( h.AwaitingChallenge() && !h.SentConnect() );

	// Changing just the port must also discard a pending accept, even
	// when it crossed a timed retry on the previous port.
	h.MarkConnectSent();
	h.RequestChallenge( nextPort );
	CHECK( h.SentConnect() && h.AwaitingChallenge() );
	h.RequestChallenge( server );
	CHECK( h.Matches( server ) && !h.Matches( nextPort ) );
	CHECK( h.AwaitingChallenge() && !h.SentConnect() );
	h.MarkConnectSent();
	h.RequestChallenge( nextPort );
	CHECK( h.Matches( nextPort ) && !h.Matches( server ) );
	CHECK( h.AwaitingChallenge() && !h.SentConnect() );

	// A manual reconnect starts a new session, even at the same address.
	h.MarkConnectSent();
	h.Reset();
	CHECK( !h.Matches( nextPort ) && !h.AwaitingChallenge() && !h.SentConnect() );
	h.RequestChallenge( nextPort );
	CHECK( !h.SentConnect() );

	h.Reset();
	h.RequestChallenge( localhost );
	CHECK( h.Matches( localhost ) && h.Matches( loopback ) && !h.Matches( server ) );
	h.Reset();
	CHECK( !h.Matches( loopback ) );
	std::puts( "Client handshake tests passed" );
}
