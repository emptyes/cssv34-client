//========= cssv34-client: fuzzing ===========================================//
//
// Purpose: Builds a small model (.mdl, .vvd, .vtx) that passes the checks in
//          datacache/studio_validate.h: two bones, a bone controller, a hitbox,
//          animations with data, an IK rule and a local hierarchy, a sequence with an event, a pose parameter,
//          a texture, a body part with one model and mesh, an attachment, a
//          flex, an IK chain and key values. The fuzzers use it as the seed and
//          as the model that a fuzzed .vvd/.vtx belongs to.
//
//=============================================================================//

#ifndef FUZZ_MDL_BUILDER_H
#define FUZZ_MDL_BUILDER_H

#include <vector>
#include <cstring>
#include <cstdint>
#include "studio_validate.h"

#ifndef IDSTUDIOHEADER
#define IDSTUDIOHEADER	(('T'<<24)+('S'<<16)+('D'<<8)+'I')
#endif

class CFuzzBlob
{
public:
	// appends size zero bytes aligned to 4 and returns their offset
	int Add( size_t size )
	{
		size_t ofs = ( m_Data.size() + 3 ) & ~(size_t)3;
		m_Data.resize( ofs + size, 0 );
		return (int)ofs;
	}
	int AddString( const char *psz ) { int ofs = Add( strlen( psz ) + 1 ); memcpy( &m_Data[ofs], psz, strlen( psz ) ); return ofs; }
	template < class T > T *At( int ofs ) { return (T *)&m_Data[ofs]; }
	std::vector<uint8_t> &Data() { return m_Data; }
private:
	std::vector<uint8_t> m_Data;
};

struct FuzzModelFiles_t
{
	std::vector<uint8_t> mdl, vvd, vtx;
};

inline FuzzModelFiles_t BuildFuzzModel()
{
	FuzzModelFiles_t files;
	CFuzzBlob b;
	const int hdr = b.Add( sizeof( studiohdr_t ) );
#define H b.At<studiohdr_t>( hdr )
	H->id = IDSTUDIOHEADER;
	H->version = 44;
	H->checksum = 0x1234;
	strcpy( H->name, "fuzz/model.mdl" );

	// bones
	const int bones = b.Add( 2 * sizeof( mstudiobone_t ) );
	H->numbones = 2;
	H->boneindex = bones - hdr;
	for ( int i = 0; i < 2; i++ )
	{
		int name = b.AddString( i ? "child" : "root" );
		int bone = bones + i * (int)sizeof( mstudiobone_t );
		b.At<mstudiobone_t>( bone )->sznameindex = name - bone;
		b.At<mstudiobone_t>( bone )->parent = i - 1;
		for ( int j = 0; j < 6; j++ )
			b.At<mstudiobone_t>( bone )->bonecontroller[j] = -1;
		b.At<mstudiobone_t>( bone )->qAlignment.w = 1.0f;
	}
	b.At<mstudiobone_t>( bones )->bonecontroller[0] = 0;
	{
		int table = b.Add( 2 );
		b.At<uint8_t>( table )[0] = 1;
		b.At<uint8_t>( table )[1] = 0;
		H->bonetablebynameindex = table - hdr;
	}

	const int ctrl = b.Add( sizeof( mstudiobonecontroller_t ) );
	H->numbonecontrollers = 1;
	H->bonecontrollerindex = ctrl - hdr;
	b.At<mstudiobonecontroller_t>( ctrl )->bone = 0;
	b.At<mstudiobonecontroller_t>( ctrl )->end = 1.0f;

	// hitbox set
	{
		const int set = b.Add( sizeof( mstudiohitboxset_t ) );
		const int box = b.Add( sizeof( mstudiobbox_t ) );
		const int name = b.AddString( "default" );
		H->numhitboxsets = 1;
		H->hitboxsetindex = set - hdr;
		b.At<mstudiohitboxset_t>( set )->sznameindex = name - set;
		b.At<mstudiohitboxset_t>( set )->numhitboxes = 1;
		b.At<mstudiohitboxset_t>( set )->hitboxindex = box - set;
		b.At<mstudiobbox_t>( box )->bone = 1;
		b.At<mstudiobbox_t>( box )->bbmax = Vector( 1, 1, 1 );
	}

	// animations: "idle", bone 0 with raw rotation and position, one frame; "ik", 4 frames
	// without bone data, with an IK rule and a local hierarchy that have compressed streams
	{
		const int desc = b.Add( 2 * sizeof( mstudioanimdesc_t ) );
		const int desc2 = desc + (int)sizeof( mstudioanimdesc_t );
		const int name = b.AddString( "idle" );
		const int name2 = b.AddString( "ik" );
		const int anim = b.Add( sizeof( mstudioanim_t ) + sizeof( Quaternion48 ) + sizeof( Vector48 ) );
		H->numlocalanim = 2;
		H->localanimindex = desc - hdr;
		mstudioanimdesc_t *pDesc = b.At<mstudioanimdesc_t>( desc );
		pDesc->sznameindex = name - desc;
		pDesc->fps = 30.0f;
		pDesc->numframes = 1;
		pDesc->animblock = 0;
		pDesc->animindex = anim - desc;
		mstudioanim_t *pAnim = b.At<mstudioanim_t>( anim );
		pAnim->bone = 0;
		pAnim->flags = STUDIO_ANIM_RAWROT | STUDIO_ANIM_RAWPOS;
		pAnim->nextoffset = 0;

		// one value stream of 4 frames, shared by all 6 components of both compressed blocks
		const int rule = b.Add( sizeof( mstudioikrule_t ) );
		const int hier = b.Add( sizeof( mstudiolocalhierarchy_t ) );
		const int comp = b.Add( 2 * sizeof( mstudiocompressedikerror_t ) );
		const int values = b.Add( 6 * sizeof( mstudioanimvalue_t ) );
		mstudioanimvalue_t *pValues = b.At<mstudioanimvalue_t>( values );
		pValues[0].num.valid = 4;
		pValues[0].num.total = 4;
		for ( int f = 0; f < 4; f++ )
			pValues[1 + f].value = (short)( f * 10 );
		for ( int c = 0; c < 2; c++ )
		{
			int ofs = comp + c * (int)sizeof( mstudiocompressedikerror_t );
			for ( int k = 0; k < 6; k++ )
			{
				b.At<mstudiocompressedikerror_t>( ofs )->scale[k] = 0.1f;
				b.At<mstudiocompressedikerror_t>( ofs )->offset[k] = (short)( values - ofs );
			}
		}

		pDesc = b.At<mstudioanimdesc_t>( desc2 );
		pDesc->sznameindex = name2 - desc2;
		pDesc->fps = 30.0f;
		pDesc->numframes = 4;
		pDesc->flags = STUDIO_ALLZEROS;
		pDesc->numikrules = 1;
		pDesc->ikruleindex = rule - desc2;
		pDesc->numlocalhierarchy = 1;
		pDesc->localhierarchyindex = hier - desc2;
		mstudioikrule_t *pRule = b.At<mstudioikrule_t>( rule );
		pRule->type = IK_SELF;
		pRule->chain = 0;
		pRule->bone = 1;
		pRule->q.w = 1.0f;
		pRule->compressedikerrorindex = comp - rule;
		pRule->start = 0.0f;
		pRule->peak = 0.25f;
		pRule->tail = 0.75f;
		pRule->end = 1.0f;
		mstudiolocalhierarchy_t *pHier = b.At<mstudiolocalhierarchy_t>( hier );
		pHier->iBone = 1;
		pHier->iNewParent = -1;
		pHier->end = 1.0f;
		pHier->localanimindex = comp + (int)sizeof( mstudiocompressedikerror_t ) - hier;
	}

	// pose parameter
	{
		const int pose = b.Add( sizeof( mstudioposeparamdesc_t ) );
		const int name = b.AddString( "move_x" );
		H->numlocalposeparameters = 1;
		H->localposeparamindex = pose - hdr;
		b.At<mstudioposeparamdesc_t>( pose )->sznameindex = name - pose;
		b.At<mstudioposeparamdesc_t>( pose )->end = 1.0f;
	}

	// sequence with one event
	{
		const int seq = b.Add( sizeof( mstudioseqdesc_t ) );
		const int label = b.AddString( "idle" );
		const int act = b.AddString( "ACT_IDLE" );
		const int ev = b.Add( sizeof( mstudioevent_t ) );
		const int evname = b.AddString( "AE_CL_PLAYSOUND" );
		const int anims = b.Add( sizeof( short ) );
		const int weights = b.Add( 2 * sizeof( float ) );
		H->numlocalseq = 1;
		H->localseqindex = seq - hdr;
		mstudioseqdesc_t *pSeq = b.At<mstudioseqdesc_t>( seq );
		pSeq->szlabelindex = label - seq;
		pSeq->szactivitynameindex = act - seq;
		pSeq->numevents = 1;
		pSeq->eventindex = ev - seq;
		pSeq->groupsize[0] = pSeq->groupsize[1] = 1;
		pSeq->animindexindex = anims - seq;
		pSeq->weightlistindex = weights - seq;
		pSeq->paramindex[0] = pSeq->paramindex[1] = -1;
		b.At<float>( weights )[0] = b.At<float>( weights )[1] = 1.0f;
		b.At<mstudioevent_t>( ev )->szeventindex = evname - ev;
		strcpy( b.At<mstudioevent_t>( ev )->options, "Default.Null" );
	}

	// texture, path and skin table
	{
		const int tex = b.Add( sizeof( mstudiotexture_t ) );
		const int name = b.AddString( "fuzz" );
		const int cd = b.Add( sizeof( int ) );
		const int cdname = b.AddString( "models/fuzz/" );
		const int skin = b.Add( sizeof( short ) );
		H->numtextures = 1;
		H->textureindex = tex - hdr;
		b.At<mstudiotexture_t>( tex )->sznameindex = name - tex;
		H->numcdtextures = 1;
		H->cdtextureindex = cd - hdr;
		*b.At<int>( cd ) = cdname - hdr;
		H->numskinref = 1;
		H->numskinfamilies = 1;
		H->skinindex = skin - hdr;
	}

	// flex description and controller
	{
		const int flex = b.Add( sizeof( mstudioflexdesc_t ) );
		const int flexname = b.AddString( "smile" );
		const int fc = b.Add( sizeof( mstudioflexcontroller_t ) );
		const int fctype = b.AddString( "default" );
		const int fcname = b.AddString( "smile" );
		H->numflexdesc = 1;
		H->flexdescindex = flex - hdr;
		b.At<mstudioflexdesc_t>( flex )->szFACSindex = flexname - flex;
		H->numflexcontrollers = 1;
		H->flexcontrollerindex = fc - hdr;
		b.At<mstudioflexcontroller_t>( fc )->sztypeindex = fctype - fc;
		b.At<mstudioflexcontroller_t>( fc )->sznameindex = fcname - fc;
		b.At<mstudioflexcontroller_t>( fc )->max = 1.0f;
	}

	// body part > model > mesh with 3 vertices
	{
		const int part = b.Add( sizeof( mstudiobodyparts_t ) );
		const int partname = b.AddString( "body" );
		const int model = b.Add( sizeof( mstudiomodel_t ) );
		const int mesh = b.Add( sizeof( mstudiomesh_t ) );
		H->numbodyparts = 1;
		H->bodypartindex = part - hdr;
		mstudiobodyparts_t *pPart = b.At<mstudiobodyparts_t>( part );
		pPart->sznameindex = partname - part;
		pPart->nummodels = 1;
		pPart->base = 1;
		pPart->modelindex = model - part;
		mstudiomodel_t *pModel = b.At<mstudiomodel_t>( model );
		strcpy( pModel->name, "body" );
		pModel->numvertices = 3;
		pModel->vertexindex = 0;
		pModel->nummeshes = 1;
		pModel->meshindex = mesh - model;
		mstudiomesh_t *pMesh = b.At<mstudiomesh_t>( mesh );
		pMesh->material = 0;
		pMesh->modelindex = model - mesh;
		pMesh->numvertices = 3;
		pMesh->vertexoffset = 0;
		pMesh->vertexdata.numLODVertexes[0] = 3;
	}

	// attachment, IK chain, key values, surface property
	{
		const int att = b.Add( sizeof( mstudioattachment_t ) );
		const int attname = b.AddString( "muzzle" );
		H->numlocalattachments = 1;
		H->localattachmentindex = att - hdr;
		b.At<mstudioattachment_t>( att )->sznameindex = attname - att;
		b.At<mstudioattachment_t>( att )->localbone = 1;

		const int chain = b.Add( sizeof( mstudioikchain_t ) );
		const int chainname = b.AddString( "leg" );
		const int link = b.Add( sizeof( mstudioiklink_t ) );
		H->numikchains = 1;
		H->ikchainindex = chain - hdr;
		b.At<mstudioikchain_t>( chain )->sznameindex = chainname - chain;
		b.At<mstudioikchain_t>( chain )->numlinks = 1;
		b.At<mstudioikchain_t>( chain )->linkindex = link - chain;
		b.At<mstudioiklink_t>( link )->bone = 1;

		const char *kv = "mdlkeyvalue { prop_data { base \"Plastic.Small\" } }";
		const int kvofs = b.AddString( kv );
		H->keyvalueindex = kvofs - hdr;
		H->keyvaluesize = (int)strlen( kv ) + 1;
		H->surfacepropindex = b.AddString( "default" ) - hdr;
	}

	H->length = (int)b.Data().size();
#undef H
	files.mdl = b.Data();

	// .vvd: 3 vertices on bone 0
	{
		CFuzzBlob v;
		const int hdr = v.Add( sizeof( vertexFileHeader_t ) );
		const int verts = v.Add( 3 * sizeof( mstudiovertex_t ) );
		const int tangents = v.Add( 3 * sizeof( Vector4D ) );
		vertexFileHeader_t *p = v.At<vertexFileHeader_t>( hdr );
		p->id = MODEL_VERTEX_FILE_ID;
		p->version = MODEL_VERTEX_FILE_VERSION;
		p->checksum = 0x1234;
		p->numLODs = 1;
		p->numLODVertexes[0] = 3;
		p->vertexDataStart = verts - hdr;
		p->tangentDataStart = tangents - hdr;
		for ( int i = 0; i < 3; i++ )
		{
			mstudiovertex_t *pv = v.At<mstudiovertex_t>( verts ) + i;
			pv->m_BoneWeights.numbones = 1;
			pv->m_BoneWeights.weight[0] = 1.0f;
			pv->m_BoneWeights.bone[0] = 0;
		}
		files.vvd = v.Data();
	}

	// .vtx: one LOD, one strip group with a triangle
	{
		using namespace OptimizedModel;
		CFuzzBlob x;
		const int hdr = x.Add( sizeof( FileHeader_t ) );
		const int repl = x.Add( sizeof( MaterialReplacementListHeader_t ) );
		const int part = x.Add( sizeof( BodyPartHeader_t ) );
		const int model = x.Add( sizeof( ModelHeader_t ) );
		const int lod = x.Add( sizeof( ModelLODHeader_t ) );
		const int mesh = x.Add( sizeof( MeshHeader_t ) );
		const int group = x.Add( sizeof( StripGroupHeader_t ) );
		const int verts = x.Add( 3 * sizeof( Vertex_t ) );
		const int indices = x.Add( 3 * sizeof( unsigned short ) );
		const int strip = x.Add( sizeof( StripHeader_t ) );
		const int change = x.Add( sizeof( BoneStateChangeHeader_t ) );

		FileHeader_t *p = x.At<FileHeader_t>( hdr );
		p->version = OPTIMIZED_MODEL_FILE_VERSION;
		p->vertCacheSize = 24;
		p->maxBonesPerStrip = 53;
		p->maxBonesPerTri = 9;
		p->maxBonesPerVert = 3;
		p->checkSum = 0x1234;
		p->numLODs = 1;
		p->materialReplacementListOffset = repl - hdr;
		p->numBodyParts = 1;
		p->bodyPartOffset = part - hdr;
		x.At<BodyPartHeader_t>( part )->numModels = 1;
		x.At<BodyPartHeader_t>( part )->modelOffset = model - part;
		x.At<ModelHeader_t>( model )->numLODs = 1;
		x.At<ModelHeader_t>( model )->lodOffset = lod - model;
		x.At<ModelLODHeader_t>( lod )->numMeshes = 1;
		x.At<ModelLODHeader_t>( lod )->meshOffset = mesh - lod;
		x.At<MeshHeader_t>( mesh )->numStripGroups = 1;
		x.At<MeshHeader_t>( mesh )->stripGroupHeaderOffset = group - mesh;
		StripGroupHeader_t *pGroup = x.At<StripGroupHeader_t>( group );
		pGroup->numVerts = 3;
		pGroup->vertOffset = verts - group;
		pGroup->numIndices = 3;
		pGroup->indexOffset = indices - group;
		pGroup->numStrips = 1;
		pGroup->stripOffset = strip - group;
		for ( int i = 0; i < 3; i++ )
		{
			Vertex_t *pv = x.At<Vertex_t>( verts ) + i;
			pv->numBones = 1;
			pv->origMeshVertID = (unsigned short)i;
			pv->boneID[0] = 0;
			x.At<unsigned short>( indices )[i] = (unsigned short)i;
		}
		StripHeader_t *pStrip = x.At<StripHeader_t>( strip );
		pStrip->numIndices = 3;
		pStrip->numVerts = 3;
		pStrip->numBones = 1;
		pStrip->flags = STRIP_IS_TRILIST;
		pStrip->numBoneStateChanges = 1;
		pStrip->boneStateChangeOffset = change - strip;
		x.At<BoneStateChangeHeader_t>( change )->hardwareID = 0;
		x.At<BoneStateChangeHeader_t>( change )->newBoneID = 0;
		files.vtx = x.Data();
	}
	return files;
}

#endif // FUZZ_MDL_BUILDER_H
