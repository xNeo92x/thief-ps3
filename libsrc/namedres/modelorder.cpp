// Converts the 3D models from the byte order of the files (diskorder.h).
//
// Objects (LGMD) and creatures (LGMM) are one block of data each: a header
// with the offsets of the tables, and the tables one behind the other.
#include <modelorder.h>
#include <diskorder.h>

#ifdef DARK_BIG_ENDIAN

#include <lg.h>
#include <mds.h>
#include <mms.h>

#include <string.h>

namespace
{

class cModelData
{
public:
	cModelData(void* data, size_t size)
		: m_pData{ static_cast<uchar*>(data) }, m_Size{ size } {}

	size_t Size() const { return m_Size; }
	uchar* At(size_t offset) const { return m_pData + offset; }
	bool Has(size_t offset, size_t bytes) const { return offset <= m_Size && bytes <= m_Size - offset; }

	template <class TYPE>
	void Records(size_t offset, size_t count) const
	{
		if (Has(offset, count * sizeof(TYPE)))
			DiskOrder(reinterpret_cast<TYPE*>(At(offset)), count);
	}

	// Floats, vectors and other 32-bit values up to the next table.
	void Words(size_t offset, size_t end) const
	{
		if (offset < end && end <= m_Size)
			DiskOrder32(At(offset), (end - offset) / 4);
	}

	void Shorts(size_t offset, size_t count) const
	{
		if (Has(offset, count * 2))
			DiskOrder16(At(offset), count);
	}

private:
	uchar* m_pData;
	size_t m_Size;
};

void Polygons(const cModelData& data, size_t offset, size_t end, uint version)
{
	while (offset + sizeof(mds_pgon) <= end)
	{
		auto* pPolygon = reinterpret_cast<mds_pgon*>(data.At(offset));
		data.Records<mds_pgon>(offset, 1);
		offset += sizeof(mds_pgon);
		// A point, a light and with a texture a uv per corner.
		const size_t indices = pPolygon->num *
			((pPolygon->type & MD_PGON_PRIM_MASK) == MD_PGON_PRIM_TMAP ? 3 : 2);
		data.Shorts(offset, indices);
		offset += indices * 2;
		if (version > 3)
			offset += sizeof(mds_pgon_aux);
	}
}

void Nodes(const cModelData& data, size_t offset, size_t end)
{
	while (offset < end)
	{
		size_t polygons = 0, size;
		switch (*data.At(offset))
		{
		case MD_NODE_RAW:
			size = sizeof(mds_node_raw);
			data.Records<mds_node_raw>(offset, 1);
			polygons = reinterpret_cast<mds_node_raw*>(data.At(offset))->num;
			break;
		case MD_NODE_SPLIT:
		{
			size = sizeof(mds_node_split);
			data.Records<mds_node_split>(offset, 1);
			const auto* pNode = reinterpret_cast<mds_node_split*>(data.At(offset));
			polygons = pNode->pgons_before + pNode->pgons_after;
			break;
		}
		case MD_NODE_CALL:
		{
			size = sizeof(mds_node_call);
			data.Records<mds_node_call>(offset, 1);
			const auto* pNode = reinterpret_cast<mds_node_call*>(data.At(offset));
			polygons = pNode->pgons_before + pNode->pgons_after;
			break;
		}
		case MD_NODE_VCALL:
			size = sizeof(mds_node_vcall);
			data.Records<mds_node_vcall>(offset, 1);
			break;
		case MD_NODE_SUBOBJ:
			size = sizeof(mds_node_subobj);
			data.Records<mds_node_subobj>(offset, 1);
			break;
		default:
			Warning(("Model with an unknown node type %d\n", *data.At(offset)));
			return;
		}
		data.Shorts(offset + size, polygons);
		offset += size + polygons * 2;
	}
}

void ObjectModel(const cModelData& data)
{
	auto* pModel = reinterpret_cast<mds_model*>(data.At(0));
	// Version 3 has a shorter header.
	const size_t header = DiskValue32(pModel->subobj_off);
	DiskOrderBytes(pModel, header < sizeof(mds_model) ? header : sizeof(mds_model), kDiskRead);

	const size_t end = pModel->mod_size < data.Size() ? pModel->mod_size : data.Size();
	data.Records<mds_subobj>(pModel->subobj_off, pModel->subobjs);
	data.Records<mds_mat>(pModel->mat_off, pModel->mats);
	if (pModel->ver > 3)
		data.Words(pModel->amat_off, pModel->amat_off + pModel->mats * pModel->amat_size);
	data.Words(pModel->uv_off, pModel->vhot_off);
	data.Words(pModel->vhot_off, pModel->point_off);
	data.Words(pModel->point_off, pModel->light_off);
	data.Records<mds_light>(pModel->light_off, (pModel->norm_off - pModel->light_off) / sizeof(mds_light));
	data.Words(pModel->norm_off, pModel->pgon_off);
	Polygons(data, pModel->pgon_off, pModel->node_off, pModel->ver);
	Nodes(data, pModel->node_off, end);
}

void MeshModel(const cModelData& data)
{
	auto* pModel = reinterpret_cast<mms_model*>(data.At(0));
	DiskOrder(pModel);
	data.Records<mms_segment>(pModel->seg_off, pModel->segs);
	if (pModel->version < 2)
		data.Records<mms_ssmatr>(pModel->smatr_off, pModel->smatrs);
	else
		data.Records<mms_smatr>(pModel->smatr_off, pModel->smatrs);
	data.Records<mms_smatseg>(pModel->smatseg_off, pModel->smatsegs);
	data.Records<mms_pgon>(pModel->pgon_off, pModel->pgons);
	data.Words(pModel->norm_off, pModel->norm_off + pModel->pgons * sizeof(mxs_vector));
	data.Words(pModel->vert_vec_off, pModel->vert_vec_off + pModel->verts * sizeof(mxs_vector));
	data.Words(pModel->vert_uvn_off, pModel->vert_uvn_off + pModel->verts * sizeof(mms_uvn));
	data.Words(pModel->weight_off, pModel->weight_off + pModel->weights * sizeof(mms_weight));
}

} // namespace

void ModelFromDisk(void* data, size_t size)
{
	const cModelData model{ data, size };
	if (size >= sizeof(mds_model) - 14 && !memcmp(data, "LGMD", 4))
		ObjectModel(model);
	else if (size >= sizeof(mms_model) && !memcmp(data, "LGMM", 4))
		MeshModel(model);
}

#endif // DARK_BIG_ENDIAN
