//========= cssv34-client: fuzzing ===========================================//
//
// Purpose: libFuzzer targets for the model checks in datacache/studio_validate.h.
//          Models come from game servers; the checks must never read outside the
//          file, and whatever they accept must be safe for the code that reads
//          the model afterwards. After a model passes, this walks its tables the
//          way the engine does (inline accessors from studio.h, and the
//          animation value decoding of bone_setup.cpp) inside an exactly sized
//          buffer, so AddressSanitizer reports anything the checks let through.
//
//          FUZZ_MDL: the input is a .mdl
//          FUZZ_VVD: the input is a .vvd of the model from mdl_builder.h
//          FUZZ_VTX: the input is a .vtx of the model from mdl_builder.h
//
//          Built and run by devtools/fuzz/run.sh (Linux, clang).
//
//=============================================================================//

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "mdl_builder.h"

static volatile unsigned g_nSink;
static void Touch( const void *p, size_t n ) { const volatile uint8_t *b = (const volatile uint8_t *)p; for ( size_t i = 0; i < n; i++ ) g_nSink += b[i]; }
static void TouchString( const char *psz ) { g_nSink += (unsigned)strlen( psz ); }

// the walk decodes from the start of a stream for every frame; keep it fast
static const int MAX_WALK_FRAMES = 1024;

// same walk as ExtractAnimValue() in public/bone_setup.cpp (both variants)
static void ExtractAnimValue( int frame, const mstudioanimvalue_t *panimvalue )
{
	if ( !panimvalue )
		return;
	if ( panimvalue->num.total == 1 && panimvalue->num.valid == 1 )
	{
		g_nSink += panimvalue[1].value;
		return;
	}
	int k = frame;
	while ( panimvalue->num.total <= k )
	{
		k -= panimvalue->num.total;
		panimvalue += panimvalue->num.valid + 1;
		if ( panimvalue->num.total == 0 )
			return;
	}
	if ( panimvalue->num.valid > k )
	{
		g_nSink += panimvalue[k + 1].value;
		if ( panimvalue->num.valid > k + 1 )
			g_nSink += panimvalue[k + 2].value;
		else if ( !( panimvalue->num.total > k + 1 ) )
			g_nSink += panimvalue[panimvalue->num.valid + 2].value;
	}
	else
	{
		g_nSink += panimvalue[panimvalue->num.valid].value;
		if ( !( panimvalue->num.total > k + 1 ) )
			g_nSink += panimvalue[panimvalue->num.valid + 2].value;
	}
}

// one chain of mstudioanim_t, frames 0..numframes-1 (as CalcRotation/CalcBonePosition)
static void WalkAnimData( const studiohdr_t *h, const mstudioanim_t *pAnim, int nFrames )
{
	while ( pAnim )
	{
		if ( pAnim->bone == 255 )
			break;
		Touch( pAnim, sizeof( *pAnim ) );
		if ( pAnim->flags & STUDIO_ANIM_RAWROT )
			Touch( pAnim->pQuat48(), sizeof( Quaternion48 ) );
		if ( pAnim->flags & STUDIO_ANIM_RAWROT2 )
			Touch( pAnim->pQuat64(), sizeof( Quaternion64 ) );
		if ( pAnim->flags & STUDIO_ANIM_RAWPOS )
			Touch( pAnim->pPos(), sizeof( Vector48 ) );
		const mstudioanim_valueptr_t *pPtrs[2] = {
			( pAnim->flags & STUDIO_ANIM_ANIMROT ) ? pAnim->pRotV() : NULL,
			( pAnim->flags & STUDIO_ANIM_ANIMPOS ) ? pAnim->pPosV() : NULL };
		for ( int p = 0; p < 2; p++ )
		{
			if ( !pPtrs[p] )
				continue;
			for ( int c = 0; c < 3; c++ )
			{
				const mstudioanimvalue_t *pValues = pPtrs[p]->offset[c] ? const_cast<mstudioanim_valueptr_t *>( pPtrs[p] )->pAnimvalue( c ) : NULL;
				for ( int f = 0; f < MIN( nFrames, MAX_WALK_FRAMES ); f++ )
					ExtractAnimValue( f, pValues );
			}
		}
		pAnim = const_cast<mstudioanim_t *>( pAnim )->pNext();
	}
}

// the 6 streams of a compressed IK error / local hierarchy animation, frames 0..nFrames-1
// and the next frame (CalcDecompressedAnimation blends two frames)
static void WalkCompressed( const mstudiocompressedikerror_t *pCompressed, int nFrames )
{
	Touch( pCompressed, sizeof( *pCompressed ) );
	for ( int c = 0; c < 6; c++ )
		for ( int f = 0; f < MIN( nFrames, MAX_WALK_FRAMES ); f++ )
			ExtractAnimValue( f, pCompressed->pAnimvalue( c ) );
}

// IK rules, local hierarchy and zero frames of an animation, as bone_setup.cpp reads them
static void WalkAnimExtras( const studiohdr_t *h, const mstudioanimdesc_t *pDesc )
{
	const mstudioikrule_t *pRules = NULL;
	if ( pDesc->ikruleindex )
		pRules = (const mstudioikrule_t *)( (const byte *)pDesc + pDesc->ikruleindex );
	else if ( pDesc->animblockikruleindex && pDesc->animblock == 0 )
		pRules = (const mstudioikrule_t *)( (const byte *)pDesc + pDesc->animblockikruleindex );
	for ( int r = 0; pRules && r < pDesc->numikrules; r++ )
	{
		const mstudioikrule_t *pRule = pRules + r;
		Touch( pRule, sizeof( *pRule ) );
		Touch( h->pIKChain( pRule->chain ), sizeof( mstudioikchain_t ) );
		// the last frame Studio_IKRuleWeight can pick, relative to iStart
		float flLast = ( pDesc->numframes - 1 ) * ( pRule->end - pRule->start );
		int nLast = flLast > 0.0f ? (int)flLast : 0;
		if ( pRule->ikerrorindex )
			Touch( (const byte *)pRule + pRule->ikerrorindex, ( (size_t)nLast + 2 ) * sizeof( mstudioikerror_t ) );
		else if ( pRule->compressedikerrorindex )
			WalkCompressed( pRule->pCompressedError(), nLast + 1 );
	}

	if ( pDesc->animblock == 0 && pDesc->localhierarchyindex )
	{
		for ( int i = 0; i < pDesc->numlocalhierarchy; i++ )
		{
			const mstudiolocalhierarchy_t *pHier = (const mstudiolocalhierarchy_t *)( (const byte *)pDesc + pDesc->localhierarchyindex ) + i;
			Touch( pHier, sizeof( *pHier ) );
			Touch( h->pBone( pHier->iBone ), sizeof( mstudiobone_t ) );
			if ( pHier->iNewParent != -1 )
				Touch( h->pBone( pHier->iNewParent ), sizeof( mstudiobone_t ) );
			if ( pHier->localanimindex )
				WalkCompressed( pHier->pLocalAnim(), pDesc->numframes - pHier->iStart );
		}
	}

	// CalcZeroframeData (version 48 and later; older ones are cleared on load)
	if ( h->version >= 48 && pDesc->zeroframeindex )
	{
		const byte *pData = (const byte *)pDesc + pDesc->zeroframeindex;
		for ( int j = 0; j < h->numbones; j++ )
		{
			if ( h->pBone( j )->flags & BONE_HAS_SAVEFRAME_POS )
			{
				Touch( pData, sizeof( Vector48 ) * pDesc->zeroframecount );
				pData += sizeof( Vector48 ) * pDesc->zeroframecount;
			}
			if ( h->pBone( j )->flags & BONE_HAS_SAVEFRAME_ROT )
			{
				Touch( pData, sizeof( Quaternion64 ) * pDesc->zeroframecount );
				pData += sizeof( Quaternion64 ) * pDesc->zeroframecount;
			}
		}
	}
}

static void WalkModel( const studiohdr_t *h )
{
	for ( int i = 0; i < h->numbones; i++ )
	{
		const mstudiobone_t *pBone = h->pBone( i );
		TouchString( pBone->pszName() );
		TouchString( pBone->pszSurfaceProp() );
		if ( pBone->parent >= 0 )
			Touch( h->pBone( pBone->parent ), sizeof( mstudiobone_t ) );
		if ( pBone->proctype )
			Touch( pBone->pProcedure(), 4 );
	}
	for ( int i = 0; i < h->numhitboxsets; i++ )
	{
		const mstudiohitboxset_t *pSet = h->pHitboxSet( i );
		TouchString( pSet->pszName() );
		for ( int j = 0; j < pSet->numhitboxes; j++ )
			Touch( h->pBone( pSet->pHitbox( j )->bone ), sizeof( mstudiobone_t ) );
	}
	for ( int i = 0; i < h->numlocalanim; i++ )
	{
		const mstudioanimdesc_t *pDesc = h->pLocalAnimdesc( i );
		TouchString( pDesc->pszName() );
		for ( int m = 0; m < pDesc->nummovements; m++ )
			Touch( pDesc->pMovement( m ), sizeof( mstudiomovement_t ) );
		if ( pDesc->sectionframes > 0 )
		{
			int nSections = pDesc->numframes / pDesc->sectionframes + 2;
			for ( int s = 0; s < nSections; s++ )
			{
				const mstudioanimsections_t *pSection = pDesc->pSection( s );
				// frames as mstudioanimdesc_t::pAnim() maps them to sections
				int nFrames = ( s == nSections - 1 ) ? 1 : MAX( 0, MIN( pDesc->sectionframes, pDesc->numframes - s * pDesc->sectionframes ) );
				if ( pSection->animblock == 0 && pSection->animindex )
					WalkAnimData( h, (const mstudioanim_t *)( (const byte *)pDesc + pSection->animindex ), nFrames );
			}
		}
		else if ( pDesc->animblock == 0 && !( pDesc->flags & STUDIO_ALLZEROS ) )
		{
			WalkAnimData( h, (const mstudioanim_t *)( (const byte *)pDesc + pDesc->animindex ), MAX( pDesc->numframes, 1 ) );
		}
		WalkAnimExtras( h, pDesc );
	}
	for ( int i = 0; i < h->numlocalseq; i++ )
	{
		const mstudioseqdesc_t *pSeq = h->pLocalSeqdesc( i );
		TouchString( pSeq->pszLabel() );
		TouchString( pSeq->pszActivityName() );
		for ( int e = 0; e < pSeq->numevents; e++ )
		{
			TouchString( const_cast<mstudioevent_t *>( pSeq->pEvent( e ) )->pszEventName() );
			TouchString( pSeq->pEvent( e )->pszOptions() );
		}
		// with groupsize[0] == 0 every y reads entry 0: walk it once, not groupsize[1] times
		int nRows = pSeq->groupsize[0] > 0 ? MAX( pSeq->groupsize[1], 1 ) : 1;
		for ( int x = 0; x < MAX( pSeq->groupsize[0], 1 ); x++ )
			for ( int y = 0; y < nRows; y++ )
				Touch( h->pLocalAnimdesc( pSeq->anim( x, y ) ), sizeof( mstudioanimdesc_t ) );
		if ( pSeq->weightlistindex )
			for ( int b = 0; b < h->numbones; b++ )
				Touch( &pSeq->pBoneweight( b )[0], sizeof( float ) );
		for ( int l = 0; l < pSeq->numautolayers; l++ )
			Touch( h->pLocalSeqdesc( pSeq->pAutolayer( l )->iSequence ), sizeof( mstudioseqdesc_t ) );
		if ( pSeq->keyvaluesize )
			Touch( pSeq->KeyValueText(), pSeq->keyvaluesize );
	}
	for ( int i = 0; i < h->numtextures; i++ )
		TouchString( h->pTexture( i )->pszName() );
	for ( int i = 0; i < h->numcdtextures; i++ )
		TouchString( h->pCdtexture( i ) );
	for ( int f = 0; f < h->numskinfamilies; f++ )
		for ( int r = 0; r < h->numskinref; r++ )
			Touch( h->pTexture( h->pSkinref( f * h->numskinref + r )[0] ), sizeof( mstudiotexture_t ) );
	for ( int i = 0; i < h->numbodyparts; i++ )
	{
		const mstudiobodyparts_t *pPart = h->pBodypart( i );
		TouchString( pPart->pszName() );
		for ( int m = 0; m < pPart->nummodels; m++ )
		{
			mstudiomodel_t *pModel = pPart->pModel( m );
			for ( int e = 0; e < pModel->numeyeballs; e++ )
				TouchString( pModel->pEyeball( e )->pszName() );
			for ( int n = 0; n < pModel->nummeshes; n++ )
			{
				const mstudiomesh_t *pMesh = pModel->pMesh( n );
				Touch( pMesh->pModel(), sizeof( mstudiomodel_t ) );
				for ( int fl = 0; fl < pMesh->numflexes; fl++ )
					Touch( h->pFlexdesc( pMesh->pFlex( fl )->flexdesc ), sizeof( mstudioflexdesc_t ) );
			}
		}
	}
	for ( int i = 0; i < h->numflexdesc; i++ )
		TouchString( h->pFlexdesc( i )->pszFACS() );
	for ( int i = 0; i < h->numflexcontrollers; i++ )
	{
		TouchString( h->pFlexcontroller( (LocalFlexController_t)i )->pszName() );
		TouchString( h->pFlexcontroller( (LocalFlexController_t)i )->pszType() );
	}
	for ( int i = 0; i < h->numlocalattachments; i++ )
	{
		TouchString( h->pLocalAttachment( i )->pszName() );
		Touch( h->pBone( h->pLocalAttachment( i )->localbone ), sizeof( mstudiobone_t ) );
	}
	for ( int i = 0; i < h->numikchains; i++ )
		for ( int l = 0; l < h->pIKChain( i )->numlinks; l++ )
			Touch( h->pBone( h->pIKChain( i )->pLink( l )->bone ), sizeof( mstudiobone_t ) );
	for ( int i = 0; i < h->numlocalposeparameters; i++ )
		TouchString( h->pLocalPoseParameter( i )->pszName() );
	for ( int i = 0; i < h->numincludemodels; i++ )
		TouchString( h->pModelGroup( i )->pszName() );
	if ( h->keyvaluesize )
		Touch( h->KeyValueText(), h->keyvaluesize );
	TouchString( h->pszSurfaceProp() );
}

// Copies the input into a heap block of its size plus nSlack zero bytes, so ASan sees reads
// past the end. The .mdl gets 4 bytes: the animation decoder reads up to 4 bytes past the end
// of a value stream on the last frame, also in standard models (see ValidateAnimValues).
static uint8_t *Copy( const uint8_t *data, size_t size, size_t nSlack = 0 )
{
	uint8_t *p = (uint8_t *)calloc( 1, size + nSlack ? size + nSlack : 1 );
	if ( size )
		memcpy( p, data, size );
	return p;
}

extern "C" int LLVMFuzzerTestOneInput( const uint8_t *data, size_t size )
{
#if defined( FUZZ_MDL )
	if ( size < sizeof( studiohdr_t ) || size > ( 1 << 24 ) )
		return 0;
	// the engine keeps only 'length' bytes of the file (UnserializeMDL)
	int nLength;
	memcpy( &nLength, data + offsetof( studiohdr_t, length ), sizeof( nLength ) );
	if ( nLength < (int)sizeof( studiohdr_t ) || (size_t)nLength > size )
		return 0;
	uint8_t *p = Copy( data, nLength, 4 );
	const studiohdr_t *h = (const studiohdr_t *)p;
	CStudioHdrValidator validator( h, nLength );
	if ( validator.Validate() )
		WalkModel( h );
	free( p );
#else
	static FuzzModelFiles_t s_Model = BuildFuzzModel();
	const studiohdr_t *h = (const studiohdr_t *)s_Model.mdl.data();
	if ( size > ( 1 << 24 ) )
		return 0;
	uint8_t *p = Copy( data, size );
	const char *pszError = NULL;
#if defined( FUZZ_VVD )
	const vertexFileHeader_t *pVvd = (const vertexFileHeader_t *)p;
	if ( size >= sizeof( vertexFileHeader_t ) && ValidateVertexData( pVvd, (int)size, 0, true ) && ValidateVertexBones( h, pVvd, 0, &pszError ) )
	{
		// what the engine reads: vertices and tangents of LOD 0, fixups
		Touch( (const byte *)pVvd + pVvd->vertexDataStart, (size_t)pVvd->numLODVertexes[0] * sizeof( mstudiovertex_t ) );
		Touch( (const byte *)pVvd + pVvd->tangentDataStart, (size_t)pVvd->numLODVertexes[0] * sizeof( Vector4D ) );
	}
#elif defined( FUZZ_VTX )
	if ( size >= sizeof( OptimizedModel::FileHeader_t ) )
		ValidateHardwareData( h, (const OptimizedModel::FileHeader_t *)p, (int)size, &pszError );
#endif
	free( p );
#endif
	return 0;
}
