// Converts the 3D models from the byte order of the files (diskorder.h) and
// aligns their tables.
//
// Objects (LGMD) and creatures (LGMM) are one block of data each: a header
// with the offsets of the tables, and the tables one behind the other. In the
// files everything is packed.
#include <modelorder.h>
#include <diskorder.h>

#ifdef DARK_BIG_ENDIAN

#include <lg.h>
#include <mds.h>
#include <mms.h>

#include <string.h>

namespace
{

// Builds the model in memory. Without a target it only counts the bytes.
class cModelBuilder
{
public:
	explicit cModelBuilder(uchar* target) : m_pTarget{ target } {}

	// Adds a table and returns its offset.
	size_t Add(const void* table, size_t bytes)
	{
		const size_t offset = Align();
		if (m_pTarget)
			memcpy(m_pTarget + offset, table, bytes);
		m_Size += bytes;
		return offset;
	}

	// Adds records which are packed in the files: "front" bytes of names and
	// types, and then the values, which are aligned in memory.
	size_t AddPacked(const uchar* records, size_t count, size_t front, size_t size)
	{
		const size_t offset = Align();
		const size_t values = (front + 3) & ~(size_t)3;
		const size_t memorySize = (values + size - front + 3) & ~(size_t)3;
		for (size_t i = 0; i < count; ++i, records += size, m_Size += memorySize)
		{
			if (!m_pTarget)
				continue;
			uchar* record = m_pTarget + m_Size;
			memset(record, 0, memorySize);
			memcpy(record, records, front);
			memcpy(record + values, records + front, size - front);
		}
		return offset;
	}

	size_t Size() const { return m_Size; }

private:
	size_t Align() { return m_Size = (m_Size + 15) & ~(size_t)15; }

	uchar* m_pTarget;
	size_t m_Size = 0;
};

// The sizes in the files, and the bytes before the first value.
enum
{
	kHeaderSize = 132,
	kHeaderFront = 70,
	kSubObjectSize = 93,
	kSubObjectFront = 9,
	kMaterialSize = 26,
	kMaterialFront = 18,
};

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

// Both return the size in memory, or 0 if the model is broken.
size_t BuildObjectModel(uchar* target, const uchar* source, size_t size)
{
	// Version 3 has a shorter header.
	uchar packedHeader[kHeaderSize] = {};
	uint firstTable;
	memcpy(&firstTable, source + kHeaderFront, sizeof(firstTable));
	firstTable = DiskValue32(firstTable);
	if (firstTable > size)
		return 0;
	memcpy(packedHeader, source, firstTable < kHeaderSize ? firstTable : kHeaderSize);

	mds_model header;
	cModelBuilder unpackedHeader(reinterpret_cast<uchar*>(&header));
	unpackedHeader.AddPacked(packedHeader, 1, kHeaderFront, kHeaderSize);
	DiskOrder(&header);
	if (header.ver <= 3)
		header.mat_flags = header.amat_off = header.amat_size = 0;

	const size_t materials = header.mats * (size_t)header.amat_size;
	if (header.mod_size < size)
		size = header.mod_size;
	if (header.uv_off > size || header.mat_off > size || header.amat_off + materials > size ||
		header.subobj_off + header.subobjs * (size_t)kSubObjectSize > size ||
		header.mat_off + header.mats * (size_t)kMaterialSize > size)
		return 0;

	cModelBuilder model(target);
	model.Add(&header, sizeof(header));
	const size_t subObjects = model.AddPacked(source + header.subobj_off, header.subobjs, kSubObjectFront, kSubObjectSize);
	const size_t materialTable = model.AddPacked(source + header.mat_off, header.mats, kMaterialFront, kMaterialSize);
	const size_t extraMaterials = materials ? model.Add(source + header.amat_off, materials) : 0;
	// The texture coordinates, points, lights and normals keep their
	// distances, because some code derives their number from them. They consist
	// of 4-byte values. The polygons and the nodes follow.
	const size_t vectors = model.Add(source + header.uv_off, size - header.uv_off);
	if (target)
	{
		auto* pModel = reinterpret_cast<mds_model*>(target);
		const size_t shift = vectors - header.uv_off;
		pModel->subobj_off = subObjects;
		pModel->mat_off = materialTable;
		pModel->amat_off = extraMaterials;
		pModel->uv_off += shift;
		pModel->vhot_off += shift;
		pModel->point_off += shift;
		pModel->light_off += shift;
		pModel->norm_off += shift;
		pModel->pgon_off += shift;
		pModel->node_off += shift;
		pModel->mod_size = model.Size();
	}
	return model.Size();
}

size_t BuildMeshModel(uchar* target, const uchar* source, size_t size)
{
	mms_model header;
	memcpy(&header, source, sizeof(header));
	DiskOrder(&header);

	cModelBuilder model(target);
	model.Add(&header, sizeof(header));
	auto* pModel = reinterpret_cast<mms_model*>(target);
	bool good = true;
	const auto add = [&](ulong mms_model::*offset, size_t bytes)
	{
		if (header.*offset > size || bytes > size - header.*offset)
		{
			good = false;
			return;
		}
		const size_t position = model.Add(source + header.*offset, bytes);
		if (target)
			pModel->*offset = position;
	};
	add(&mms_model::map_off, header.seg_off - header.map_off);
	add(&mms_model::seg_off, header.segs * sizeof(mms_segment));
	add(&mms_model::smatr_off, header.smatrs * (header.version < 2 ? sizeof(mms_ssmatr) : sizeof(mms_smatr)));
	add(&mms_model::smatseg_off, header.smatsegs * sizeof(mms_smatseg));
	add(&mms_model::pgon_off, header.pgons * sizeof(mms_pgon));
	add(&mms_model::norm_off, header.pgons * sizeof(mxs_vector));
	add(&mms_model::vert_vec_off, header.verts * sizeof(mxs_vector));
	add(&mms_model::vert_uvn_off, header.verts * sizeof(mms_uvn));
	add(&mms_model::weight_off, header.weights * sizeof(mms_weight));
	return good ? model.Size() : 0;
}

void ObjectModel(const cModelData& data)
{
	auto* pModel = reinterpret_cast<mds_model*>(data.At(0)); // already converted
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
	auto* pModel = reinterpret_cast<mms_model*>(data.At(0)); // already converted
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

size_t ModelFromDisk(void* target, const void* source, size_t size)
{
	auto* pSource = static_cast<const uchar*>(source);
	auto* pTarget = static_cast<uchar*>(target);
	if (size >= kHeaderFront + 40 && !memcmp(source, "LGMD", 4))
	{
		const size_t memorySize = BuildObjectModel(pTarget, pSource, size);
		if (target && memorySize)
			ObjectModel(cModelData{ target, memorySize });
		return memorySize;
	}
	if (size >= sizeof(mms_model) && !memcmp(source, "LGMM", 4))
	{
		const size_t memorySize = BuildMeshModel(pTarget, pSource, size);
		if (target && memorySize)
			MeshModel(cModelData{ target, memorySize });
		return memorySize;
	}
	return 0;
}

#endif // DARK_BIG_ENDIAN
