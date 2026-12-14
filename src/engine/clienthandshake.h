#ifndef CLIENTHANDSHAKE_H
#define CLIENTHANDSHAKE_H

#include "tier1/netadr.h"

// Local bookkeeping only. v34 does not echo a client attempt ID. Bind
// replies to the address we actually sent to, including the game port.
class CClientHandshake
{
public:
	CClientHandshake() { Reset(); }

	void Reset()
	{
		m_Peer.Clear();
		m_bAwaitingChallenge = false;
		m_bSentConnect = false;
	}

	void RequestChallenge( const netadr_t &peer )
	{
		// An accept from the previous send may cross a timed retry.
		// Only keep it eligible for the same peer in the same session.
		if ( m_Peer != peer )
			m_bSentConnect = false;
		m_Peer = peer;
		m_bAwaitingChallenge = true;
	}

	bool HasPeer() const { return m_Peer.GetType() != NA_NULL; }
	const netadr_t &Peer() const { return m_Peer; }

	bool Matches( const netadr_t &from ) const
	{
		// NET_GetLoopPacket supplies NA_LOOPBACK without an IP or port.
		return HasPeer() && ( m_Peer == from || ( m_Peer.IsLocalhost() && from.IsLoopback() ) );
	}

	bool AwaitingChallenge() const { return m_bAwaitingChallenge; }
	bool SentConnect() const { return m_bSentConnect; }
	void MarkConnectSent()
	{
		m_bAwaitingChallenge = false;
		m_bSentConnect = true;
	}

private:
	netadr_t m_Peer;
	bool m_bAwaitingChallenge;
	bool m_bSentConnect;
};

#endif
