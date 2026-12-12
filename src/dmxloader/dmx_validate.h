#pragma once

// Bounds used by the binary DMX reader before accessing tables or reading records.
namespace DmxValidate
{
	inline bool Index( int index, int count )
	{
		return index >= 0 && index < count;
	}

	// Variable-length records take at least one byte each.
	inline bool Count( int count, int bytesRemaining )
	{
		return count >= 0 && count <= bytesRemaining;
	}

	inline bool ElementArray( int count, int bytesRemaining )
	{
		// Each serialized element reference occupies four bytes.
		return Count( count, bytesRemaining / 4 );
	}
}
