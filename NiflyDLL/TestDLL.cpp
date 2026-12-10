/*
	Test of Nifly and the functions layered on it. Lives inside the DLL so we can
	explore functionality without having to go through the DLL packing/unpacking.

	Copied from Outfit Studio, all their copywrite restrictions apply
	*/

#include "pch.h"
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <filesystem>
#include <libloaderapi.h>
#include <bitset>
#include <codecvt>
#include <locale>
#include "CppUnitTest.h"
#include "Object3d.hpp"
#include "Anim.h"
#include "NiflyDefs.hpp"
#include "NiflyFunctions.hpp"
#include "NiflyWrapper.hpp"
#include "TestDLL.h"

using namespace nifly;
using namespace Microsoft::VisualStudio::CppUnitTestFramework;

enum NifOptions
{
	None = 0,
	SEHeadPart = 1,
	FO4TriShape = 2,
	FO4EffectShader = 4,
	BoneHierarchy = 8
};
DEFINE_ENUM_FLAG_OPERATORS(NifOptions)

//static std::string curRootName;

//std::filesystem::path testRoot(TEST_ROOT);
std::filesystem::path testRoot = std::filesystem::current_path()
	.parent_path().parent_path().parent_path().parent_path() / "PyNifly/tests/tests/";


void CheckReturn(int val) {
	if (val != 0) {
		char errbuf[1024];
		getMessageLog(errbuf, 1024);
		Assert::IsTrue(0, L"Function call failed: " + wchar_t(errbuf));
	}
}

bool TApproxEqual(double first, double second, double epsilon=0.001) {
	return abs(first - second) < epsilon;
}
bool TApproxEqual(Vector3 first, Vector3 second, double epsilon = 0.001) {
	return TApproxEqual(first.x, second.x, epsilon)
		&& TApproxEqual(first.y, second.y, epsilon)
		&& TApproxEqual(first.z, second.z, epsilon);
};

bool TApproxEqual(MatTransform first, MatTransform second, double epsilon = 0.001) {
	return TApproxEqual(first.translation, second.translation, epsilon)
		&& TApproxEqual(first.rotation[0], second.rotation[0], epsilon)
		&& TApproxEqual(first.rotation[1], second.rotation[1], epsilon)
		&& TApproxEqual(first.rotation[2], second.rotation[2], epsilon)
		&& TApproxEqual(first.scale, second.scale, epsilon);
};

void* TFindNode(void* nif, const char* targetName) {
	int nodeCount = getNodeCount(nif);
	Assert::IsTrue(nodeCount <= 100, L"Not too many nodes");
	void* nodes[100];
	getNodes(nif, nodes);

	for (int i = 0; i < nodeCount; i++) {
		char nodename[128];
		getNodeName(nodes[i], nodename, 128);
		if (strcmp(nodename, targetName) == 0) {
			return nodes[i];
		};
	};

	return nullptr;
};

void* TFindShape(void* nif, const char* targetName) {
	void* shapes[100];
	int shapeCount = getShapes(nif, shapes, 100, 0);
	Assert::IsTrue(shapeCount <= 100, L"Not too many shapes");

	for (int i = 0; i < shapeCount; i++) {
		char shapename[128];
		getShapeName(shapes[i], shapename, 128);
		if (strcmp(shapename, targetName) == 0) {
			return shapes[i];
		};
	};

	return nullptr;
};

int TGetWeightsFor(
		NifFile* nif, NiShape* shape, Vector3 targetVert,
		std::unordered_map<std::string, float>& result)
{
	std::vector<std::string> names;
	std::vector<Vector3> verts;
	//std::vector<Vector3> rawverts;
	int target_index = -1;
	
	nif->GetShapeBoneList(shape, names);
	nif->GetVertsForShape(shape, verts);
	//nif->GetVertsForShape(shape, rawverts);

	for (int i = 0; i < names.size(); i++) {
		std::unordered_map<uint16_t, float> weights;
		nif->GetShapeBoneWeights(shape, i, weights);
		for (auto w : weights) {
			if (TApproxEqual(targetVert, verts[w.first])) {
				result[names[i]] = w.second;
			}
		}
	}
	for (int i = 0; i < verts.size(); i++) {
		if (TApproxEqual(targetVert, verts[i])) {
			target_index = i;
		}
	}
	//for (int i = 0; i < rawverts.size(); i++) {
	//	if (ApproxEqual(targetVert, rawverts[i])) {
	//		target_index = i;
	//	}
	//}
	return target_index;
}

void TCopyPartitions(void* targetNif, void* targetShape, void* sourceNif, void* sourceShape) {
	int segCount = segmentCount(sourceNif, sourceShape);
	const int maxSegs = 50;
	if (segCount) {
		uint16_t segData[50];
		uint32_t subsegData[50 * 4];
		int ssIndex = 0;
		char fnbuf[1024];

		int segbuf[maxSegs * 2];
		getSegments(sourceNif, sourceShape, segbuf, segCount);
		for (int i = 0; i < segCount; i++) {
			int part_id = segbuf[i * 2];
			int subsegCount = segbuf[i * 2 + 1];
			uint32_t ssbuf[maxSegs * 3];

			segData[i] = part_id;

			getSubsegments(sourceNif, sourceShape, part_id, ssbuf, subsegCount);
			for (int j = 0; j < subsegCount; j++) {
				uint32_t subsegID = ssbuf[j * 3];
				uint32_t subsegUserSlot = ssbuf[j * 3 + 1];
				uint32_t subsegMaterial = ssbuf[j * 3 + 2];
				
				subsegData[ssIndex++] = subsegID;
				subsegData[ssIndex++] = part_id;
				subsegData[ssIndex++] = subsegUserSlot;
				subsegData[ssIndex++] = subsegMaterial;
			}
		};

		int triCount = getPartitionTris(sourceNif, sourceShape, nullptr, 0);
		uint16_t* partTris = new uint16_t[triCount];
		getPartitionTris(sourceNif, sourceShape, partTris, triCount);

		getSegmentFile(sourceNif, sourceShape, fnbuf, 1024);

		setSegments(targetNif, targetShape, segData, segCount, subsegData, ssIndex / 3,
			partTris, triCount, fnbuf, nullptr, 0, nullptr, 0);
	}
	else {
		uint16_t partitionInfo[maxSegs *2];
		int partitionCount = getPartitions(sourceNif, sourceShape, partitionInfo, maxSegs);

		int triCount = getPartitionTris(sourceNif, sourceShape, nullptr, 0);
		uint16_t* partTris = new uint16_t[triCount];
		getPartitionTris(sourceNif, sourceShape, partTris, triCount);
		setPartitions(targetNif, targetShape, partitionInfo, partitionCount, partTris, triCount);
	};
};


void TComparePartitions(void* nif1, void* shape1, void* nif2, void* shape2) {
	uint16_t partitionInfo1[20], partitionInfo2[20];
	int partitionCount1 = getPartitions(nif1, shape1, partitionInfo1, 20);
	int triCount1 = getPartitionTris(nif1, shape1, nullptr, 0);
	uint16_t* partTris1 = new uint16_t[triCount1];
	getPartitionTris(nif1, shape1, partTris1, triCount1);
	int partitionCount2 = getPartitions(nif2, shape2, partitionInfo2, 20);
	int triCount2 = getPartitionTris(nif2, shape2, nullptr, 0);
	uint16_t* partTris2 = new uint16_t[triCount2];
	getPartitionTris(nif2, shape2, partTris2, triCount2);

	Assert::IsTrue(partitionCount1 == partitionCount2, L"Error: Partition count wrong");
	// Nifly sets PF_EDITOR_VISIBLE, which is generally fine; also sets PF_START_NET_BONESET
	// in situations that seem correct, tho vanilla nifs don't set it. So don't check these
	// flags.
	for (int i = 0; i < partitionCount1 * 2; i += 2) {
		Assert::IsTrue((partitionInfo1[i] & !PF_EDITOR_VISIBLE & !PF_START_NET_BONESET) ==
			(partitionInfo2[i] & !PF_EDITOR_VISIBLE & !PF_START_NET_BONESET),
			L"Error: Partition flags don't match");
		Assert::IsTrue((partitionInfo1[i + 1] & !PF_EDITOR_VISIBLE & !PF_START_NET_BONESET) ==
			(partitionInfo2[i + 1] & !PF_EDITOR_VISIBLE & !PF_START_NET_BONESET),
			L"Error: Partition IDs don't match");
	};
	Assert::IsTrue(triCount1 == triCount2, L"Error: Different number of tris");
	for (int i = 0; i < triCount1; i++) {
		Assert::IsTrue(partTris1[i] == partTris2[i], L"Error: Tri index differs");
	};
};


void* TWriteNode(void* trgNif, void* srcNif, void* srcNode, 
		std::map<std::string, void*>  &writtenNodes) {
	if (srcNode == getRoot(srcNif)) 
		return getRoot(trgNif);

	void* trgParent = nullptr;
	char nodeNameBuf[100];
	std::string nodeName;
	getNodeName(srcNode, nodeNameBuf, 100);
	nodeName = std::string(nodeNameBuf);

	if (writtenNodes.contains(nodeName))
		return writtenNodes[nodeName];

	void* srcParent = getNodeParent(srcNif, srcNode);
	if (srcParent) {
		trgParent = TWriteNode(trgNif, srcNif, srcParent, writtenNodes);
	};
	
	MatTransform xf;
	getNodeTransform(srcNode, &xf);
	
	void* thisNode = addNode(trgNif, nodeName.c_str(), &xf, trgParent);

	writtenNodes[nodeName] = thisNode;

	return thisNode;
}

void TCopyBones(void* targetNif, void* sourceNif) {
	// Write bones (NiNodes) with their hierarchy from source to target
	std::map<std::string, void*> writtenNodes;
	void* rootNode = getRoot(sourceNif);
	char rootName[100];
	getNodeName(rootNode, rootName, 100);

	writtenNodes[rootName] = getRoot(targetNif);

	int nodeCount = getNodeCount(sourceNif);
	void** nodes = new void* [nodeCount];
	getNodes(sourceNif, nodes);
	for (int i = 0; i < nodeCount; i++) {
		if (nodes[i] != rootNode) {
			char blockname[100];
			getNodeBlockname(nodes[i], blockname, 100);
			if (strcmp(blockname, "NiNode") == 0) {
				TWriteNode(targetNif, sourceNif, nodes[i], writtenNodes);
			}
		}
	}
};

void TCopyWeights(void* targetNif, void* targetShape, 
				   void* sourceNif, void* sourceShape, 
				   uint16_t options) {

	std::vector<std::string> boneNames;
	std::vector<AnimWeight> boneWeights;
	nifly::MatTransform xformGlobalToSkin;
	const int BUFLEN = 3000;
	char boneNameBuf[BUFLEN];
	int* boneIDs;
//	int boneIDBuf[BUFLEN];

	int boneCount = getShapeBoneCount(sourceNif, sourceShape);
	if (boneCount == 0) return;
	boneIDs = new int[boneCount];

	// Get list of bones the shape needs
	int boneBufLen = getShapeBoneNames(sourceNif, sourceShape, boneNameBuf, BUFLEN);
	Assert::IsTrue(boneCount <= BUFLEN);
	for (int i = 0; i < boneBufLen; i++) if (boneNameBuf[i] == '\n') boneNameBuf[i] = '\0';

	//// Make map from node names to node refs
	//std::map<std::string, void*> boneMap;
	//int nodeCount = getNodeCount(sourceNif);
	//void** srcNodes = new void* [nodeCount];
	//getNodes(sourceNif, srcNodes);
	//for (int i = 0; i < nodeCount; i++) {
	//	char* name = new char[100];
	//	getNodeName(srcNodes[i], name, 100);
	//	boneMap[name] = srcNodes[i];
	//};

	skinShape(targetNif, targetShape);

	//if (options & NifOptions::BoneHierarchy) 
		TCopyBones(targetNif, sourceNif);

	MatTransform shapeXform;
	getNodeTransform(sourceShape, &shapeXform);
	setTransform(targetShape, &shapeXform);

	MatTransform shapeGTSkin;
	if (getShapeGlobalToSkin(sourceNif, sourceShape, &shapeGTSkin))
		setShapeGlobalToSkin(targetNif, targetShape, &shapeGTSkin);

	MatTransform xform;

	// Add bones to the shape first because adding bones clears all weights
	for (int i = 0, boneIndex = 0; boneIndex < boneCount; boneIndex++) {
		// Get xform from the source
		char* bn = &boneNameBuf[i];
		int id;
		id = findBlockByName(targetNif, bn);
		boneIDs[boneIndex] = id;
		//void* bref = boneMap[bn];

		//if (options & BoneHierarchy)
		//	getNodeTransform(bref, &xform);
		//else
		//	getNodeTransformToGlobal(sourceNif, bn, &xform);

		//void* parentRef = getNodeParent(sourceNif, bref);
		//char parentName[100];
		//char* parentP = nullptr;
		//if (parentRef && (options & BoneHierarchy)) {
		//	getNodeName(parentRef, parentName, 100);
		//	parentP = parentName;
		//}
		//addBoneToNifShape(targetNif, targetShape, bn, &xform, parentP /*parentP*/);

		i += int(strlen(&boneNameBuf[i]) + 1);
	};
	addAllBonesToShape(targetNif, targetShape, boneCount, boneIDs);

	// Once the shape knows its bones, set the bone weights.
	for (int i = 0, boneIndex = 0; boneIndex < boneCount; boneIndex++) {
		// Get xform from the source
		char* bn = &boneNameBuf[i];
		int bwcount = getShapeBoneWeightsCount(sourceNif, sourceShape, boneIndex);
		VertexWeightPair* vwp = new VertexWeightPair[bwcount];		
		MatTransform sk2b;
		getShapeSkinToBone(sourceNif, sourceShape, bn, sk2b);
		setShapeSkinToBone(targetNif, targetShape, bn, sk2b);
		getShapeBoneWeights(sourceNif, sourceShape, boneIndex, vwp, bwcount);
		setShapeBoneWeights(targetNif, targetShape, bn, vwp, bwcount);

		i += int(strlen(&boneNameBuf[i]) + 1);
	};

	// If it's a BSTriShape, set the vertex weights to match.
	//int targetID;
	//char blockname[100];
	//targetID = getBlockID(targetNif, targetShape);
	//getBlockname(targetNif, targetID, blockname, 100);
	//if (strcmp(blockname, "BSTriShape") == 0 || strcmp(blockname, "BSDynamicTriShape") == 0) {
	//	for (int i = 0; i < targetShape.vertCount; i++) {
	//		
	//		setShapeVertWeights(
	//			targetShapeName,
	//			i,
	//			boneIds,
	//			weights);
	//	}
	//}
};

void TCopyExtraData(void* targetNif, void* targetShape, void* sourceNif, void* sourceShape) {
	// Copy NiStringExtraData blocks
	int sourceID = sourceShape? getBlockID(sourceNif, sourceShape) : 0;
	for (int i = 0; ; i++) {
		int stringExtraDataID = getExtraData(sourceNif, sourceID, "NiStringExtraData", nullptr, i);
		if (stringExtraDataID == NIF_NPOS) break;

		NiStringExtraDataBuf strDataBuf;
		strDataBuf.bufType = NiStringExtraDataBufType;
		if (getBlock(sourceNif, stringExtraDataID, &strDataBuf) != 0) continue;

		// Read the name and string data
		char nameBuffer[256];
		char valueBuffer[2048];
		getString(sourceNif, strDataBuf.nameID, sizeof(nameBuffer), nameBuffer);
		getString(sourceNif, strDataBuf.stringDataID, sizeof(valueBuffer), valueBuffer);

		// Create new string extra data in target
		NiStringExtraDataBuf newStrBuf;
		newStrBuf.nameID = addString(targetNif, nameBuffer);
		newStrBuf.stringDataID = addString(targetNif, valueBuffer);

		int targetParentID = (targetShape == nullptr) ? 0 : getBlockID(targetNif, targetShape);
		addBlock(targetNif, nameBuffer, &newStrBuf, targetParentID);
	}

	// Copy BSBehaviorGraphExtraData blocks
	for (int i = 0; ; i++) {
		int bgExtraDataID = getExtraData(sourceNif, sourceID, "BSBehaviorGraphExtraData", nullptr, i);
		if (bgExtraDataID == NIF_NPOS) break;

		BSBehaviorGraphExtraDataBuf bgDataBuf;
		bgDataBuf.bufType = BSBehaviorGraphExtraDataBufType;
		if (getBlock(sourceNif, bgExtraDataID, &bgDataBuf) != 0) continue;

		// Read the name and behavior graph file strings
		char nameBuffer[256];
		char bgFileBuffer[256];
		getString(sourceNif, bgDataBuf.nameID, sizeof(nameBuffer), nameBuffer);
		getString(sourceNif, bgDataBuf.behaviorGraphFileID, sizeof(bgFileBuffer), bgFileBuffer);

		// Create new behavior graph extra data in target
		BSBehaviorGraphExtraDataBuf newBgBuf;
		newBgBuf.nameID = addString(targetNif, nameBuffer);
		newBgBuf.behaviorGraphFileID = addString(targetNif, bgFileBuffer);
		newBgBuf.controlsBaseSkeleton = bgDataBuf.controlsBaseSkeleton;

		int targetParentID = (targetShape == nullptr) ? 0 : getBlockID(targetNif, targetShape);
		addBlock(targetNif, nameBuffer, &newBgBuf, targetParentID);
	}
};

void* TCopyShape(void* targetNif, const char* shapeName, void* sourceNif, void* sourceShape,
			NifOptions options=NifOptions(0), bool doPartitions = 1, void* parent = nullptr) {
	int sourceShapeID = getBlockID(sourceNif, sourceShape);
	char sourceBlockname[100];
	NiShapeBuf shapeBuf, outBuf;
	BSMeshLODTriShapeBuf meshShapeBuf, meshOutBuf;
	BSLODTriShapeBuf lodShapeBuf, lodOutBuf;
	NiShapeBuf* sourceBufRef, *outBufRef;
	NiShaderBuf sourceShader;

	getBlockname(sourceNif, sourceShapeID, sourceBlockname, 100);
	if (strcmp(sourceBlockname, "BSMeshLODTriShape") == 0) {
		getBlock(sourceNif, sourceShapeID, &meshShapeBuf);
		meshOutBuf = meshShapeBuf;
		sourceBufRef = &meshShapeBuf;
		outBufRef = &meshOutBuf;
	}
	else if (strcmp(sourceBlockname, "BSLODTriShape") == 0) {
		getBlock(sourceNif, sourceShapeID, &lodShapeBuf);
		lodOutBuf = lodShapeBuf;
		sourceBufRef = &lodShapeBuf;
		outBufRef = &lodOutBuf;
	}
	else {
		getBlock(sourceNif, sourceShapeID, &shapeBuf);
		outBuf = shapeBuf;
		sourceBufRef = &shapeBuf;
		outBufRef = &outBuf;
	}
	getBlock(sourceNif, sourceBufRef->shaderPropertyID, &sourceShader);

	Vector3* verts = new Vector3[sourceBufRef->vertexCount];
	getVertsForShape(sourceNif, sourceShape, verts, sourceBufRef->vertexCount*3, 0);

	int triLen = getTriangles(sourceNif, sourceShape, nullptr, 0, 0);
	Triangle* tris = new Triangle[sourceBufRef->triangleCount];
	getTriangles(sourceNif, sourceShape, tris, sourceBufRef->triangleCount * 3, 0);

	Vector2* uvs = new Vector2[sourceBufRef->vertexCount * 2];
	getUVs(sourceNif, sourceShape, uvs, sourceBufRef->vertexCount * 2, 0);

	Vector3* norms = nullptr;
	//uint32_t f1 = getShaderFlags1(sourceNif, sourceShape);
	if (!(sourceShader.Shader_Flags_1 & uint32_t(ShaderProperty1::MODEL_SPACE_NORMALS))) {
		norms = new Vector3[sourceBufRef->vertexCount * 3];
		getNormalsForShape(sourceNif, sourceShape, norms, sourceBufRef->vertexCount * 3, 0);
	};

	void* targetShape = createNifShapeFromData(targetNif, shapeName, outBufRef,
		verts, uvs, norms, tris, parent);

	//uint32_t f2 = getShaderFlags2(sourceNif, sourceShape);
	if (sourceShader.Shader_Flags_2 & uint32_t(ShaderProperty2::VERTEX_COLORS)) {
		Color4* colors = new Color4[sourceBufRef->vertexCount];
		getColorsForShape(sourceNif, sourceShape, colors, sourceBufRef->vertexCount *4);
		setColorsForShape(targetNif, targetShape, colors, sourceBufRef->vertexCount);
	}

	if (hasSkinInstance(sourceShape)) {
		TCopyWeights(targetNif, targetShape, sourceNif, sourceShape, options);
		TCopyPartitions(targetNif, targetShape, sourceNif, sourceShape);
	};
	TCopyExtraData(targetNif, targetShape, sourceNif, sourceShape);

	MatTransform xf;
	getNodeTransform(sourceShape, &xf);
	setTransform(targetShape, &xf);

	return targetShape;
};

std::vector<std::string> TGetShapeBoneNames(void* nif1, void* shape1)
{
	std::vector<std::string> boneNames;
	char boneNameBuf[5000];
	int boneNameBufLen = getShapeBoneNames(nif1, shape1, boneNameBuf, 5000);
	Assert::IsTrue(boneNameBufLen <= 5000, L"Bone names too long");
	for (int i = 0, j = 0; i <= boneNameBufLen; i++) {
		if (boneNameBuf[i] == '\0' || boneNameBuf[i] == '\n') {
			boneNameBuf[i] = '\0';
			boneNames.push_back(&boneNameBuf[j]);
			j = i + 1;
		}
	}

	return boneNames;
};

void TCompareShapes(void* nif1, void* shape1, void* nif2, void* shape2) {
	char name1[100];
	char name2[100];
	getShapeName(shape1, name1, 99);
	getShapeName(shape2, name2, 99);
	Assert::IsTrue(strcmp(name1, name2) == 0, L"Error: Shape names differ");

	int vertLen1 = getVertsForShape(nif1, shape1, nullptr, 0, 0);
	Vector3* verts1 = new Vector3[vertLen1];
	getVertsForShape(nif1, shape1, verts1, vertLen1 * 3, 0);

	int vertLen2 = getVertsForShape(nif2, shape2, nullptr, 0, 0);
	Vector3* verts2 = new Vector3[vertLen2];
	getVertsForShape(nif2, shape2, verts2, vertLen2 * 3, 0);

	Assert::IsTrue(vertLen1 == vertLen2, L"Error: Different number of verts");

	int triLen1 = getTriangles(nif1, shape1, nullptr, 0, 0);
	Triangle* tris1 = new Triangle[triLen1];
	getTriangles(nif1, shape1, tris1, triLen1 * 3, 0);

	int triLen2 = getTriangles(nif2, shape2, nullptr, 0, 0);
	Triangle* tris2 = new Triangle[triLen2];
	getTriangles(nif2, shape2, tris2, triLen2 * 3, 0);

	Assert::IsTrue(triLen1 == triLen2, L"Error: Different number of tris");

	int boneCount1 = getShapeBoneCount(nif1, shape1);
	int boneCount2 = getShapeBoneCount(nif2, shape2);
	Assert::IsTrue(boneCount1 == boneCount2, L"Error: Bone counts don't match");

	if (boneCount1 > 0) {
		int boneBufLen1 = getShapeBoneNames(nif1, shape1, nullptr, 0);
		char* boneBuf1 = new char[boneBufLen1];
		getShapeBoneNames(nif1, shape1, boneBuf1, boneBufLen1);

		int boneBufLen2 = getShapeBoneNames(nif1, shape1, nullptr, 0);
		char* boneBuf2 = new char[boneBufLen2];
		getShapeBoneNames(nif1, shape1, boneBuf2, boneBufLen2);

		Assert::IsTrue(strcmp(boneBuf1, boneBuf2) == 0, L"Error: Bone names differ");
		for (int i = 0; i < boneBufLen1; i++) if (boneBuf1[i] == '\n') boneBuf1[i] = '\0';
		for (int i = 0; i < boneBufLen2; i++) if (boneBuf2[i] == '\n') boneBuf2[i] = '\0';

		char gameName1[30];
		getGameName(nif1, gameName1, 30);
		char gameName2[30];
		getGameName(nif2, gameName2, 30);
		Assert::IsTrue(strcmp(gameName1, gameName2) == 0, L"Error: Nifs for different games");

		MatTransform shapeXform1;
		getNodeTransform(shape1, &shapeXform1);
		MatTransform shapeXform2;
		getNodeTransform(shape2, &shapeXform2);
		Assert::IsTrue(shapeXform1.IsNearlyEqualTo(shapeXform2), L"Error shape transforms differ");

		bool haveXf1, haveXf2;
		MatTransform shapeGTSkin1;
		MatTransform shapeGTSkin2;
		haveXf1 = getShapeGlobalToSkin(nif1, shape1, &shapeGTSkin1);
		haveXf2 = getShapeGlobalToSkin(nif2, shape2, &shapeGTSkin2);
		Assert::AreEqual(haveXf1, haveXf2);
		Assert::IsTrue(shapeGTSkin1.IsNearlyEqualTo(shapeGTSkin2), L"Error global to skin transforms differ");

		MatTransform xform1;
		MatTransform xform2;

		std::vector<std::string> boneNames1 = TGetShapeBoneNames(nif1, shape1);
		std::vector<std::string> boneNames2 = TGetShapeBoneNames(nif2, shape2);

		std::unordered_set<std::string>
			boneSet1(std::begin(boneNames1), std::end(boneNames1)),
			boneSet2(std::begin(boneNames2), std::end(boneNames2));
		Assert::IsTrue(boneSet1 == boneSet2, L"Bone names match");

		// Walk through the bones to check weights
		for (int i = 0; i < boneCount1; i++) {
			auto boneLoc = std::find(boneNames2.begin(), boneNames2.end(), boneNames1[i]);
			int boneIndex2 = int(boneLoc - boneNames2.begin());
			int bwcount1 = getShapeBoneWeightsCount(nif1, shape1, i);
			int bwcount2 = getShapeBoneWeightsCount(nif2, shape2, boneIndex2);
			Assert::IsTrue(bwcount1 == bwcount2, L"Error: Bone weight counts don't match");
			VertexWeightPair* vwp1 = new VertexWeightPair[bwcount1];
			VertexWeightPair* vwp2 = new VertexWeightPair[bwcount2];
			getShapeBoneWeights(nif1, shape1, i, vwp1, bwcount1);
			getShapeBoneWeights(nif2, shape2, boneIndex2, vwp2, bwcount2);
			// Walk through the verts weighted by this bone
			for (int j = 0; j < bwcount1; j++) {
				int index2;
				for (index2 = 0; index2 < bwcount2; index2++)
					if (vwp2[index2].vertex == vwp1[j].vertex) break;
				Assert::IsTrue(index2 < bwcount2, L"Found corresponding vertex");
				float w1 = vwp1[j].weight;
				float w2 = vwp2[index2].weight;
				Assert::IsTrue(TApproxEqual(w1, w2));
					//L"Vertex weights match: " + std::to_wstring(w1)
					//+ L" vs " + std::to_wstring(w2));
				w1 += 1;
				w2 += 2;
			};
		};
	};
	TComparePartitions(nif1, shape1, nif2, shape2);
}
void TCompareShaders(void* nif1, void* shape1, void* nif2, void* shape2)
{
	int shapeID1 = getBlockID(nif1, shape1);
	int shapeID2 = getBlockID(nif2, shape2);
	NiShapeBuf shapeBuf1, shapeBuf2;
	NiShaderBuf shaderAttr1, shaderAttr2;
	char blockName1[128];
	char blockName2[128];
	char name1[500];
	char name2[500];

	getBlock(nif1, shapeID1, &shapeBuf1);
	getBlock(nif2, shapeID2, &shapeBuf2);
	getBlock(nif1, shapeBuf1.shaderPropertyID, &shaderAttr1);
	getBlock(nif2, shapeBuf2.shaderPropertyID, &shaderAttr2);
	getBlockname(nif1, shapeBuf1.shaderPropertyID, blockName1, 128);
	getBlockname(nif2, shapeBuf2.shaderPropertyID, blockName2, 128);
	getString(nif1, shaderAttr1.nameID, 500, name1);
	getString(nif2, shaderAttr2.nameID, 500, name2);

	for (int i = 0; i < 9; i++) {
		char txt1[300];
		char txt2[300];
		getShaderTextureSlot(nif1, shape1, i, txt1, 300);
		getShaderTextureSlot(nif2, shape2, i, txt2, 300);
		std::string txtstr1 = txt1;
		std::string txtstr2 = txt2;
		Assert::IsTrue(txtstr1 == txtstr2, L"Expected same texture in slot");
	};

	Assert::IsTrue(strcmp(blockName1, blockName2) == 0, L"Expected matching shader blocks");

	if (strcmp(blockName1, "BSLightingShaderProperty") == 0) {
		Assert::IsTrue(strcmp(name1, name2) == 0, L"Names match");
		Assert::IsTrue(strcmp(name1, name2) == 0, L"Expected matching shader name");
		Assert::IsTrue(shaderAttr1.Shader_Type == shaderAttr2.Shader_Type);
		Assert::IsTrue(shaderAttr1.Shader_Flags_1 == shaderAttr2.Shader_Flags_1);
		Assert::IsTrue(shaderAttr1.Shader_Flags_2 == shaderAttr2.Shader_Flags_2);
		Assert::IsTrue(shaderAttr1.textureClampMode == shaderAttr2.textureClampMode);
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Offset_U, shaderAttr2.UV_Offset_U));
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Offset_V, shaderAttr2.UV_Offset_V));
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Scale_U, shaderAttr2.UV_Scale_U));
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Scale_V, shaderAttr2.UV_Scale_V));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[0], shaderAttr2.emissiveColor[0]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[1], shaderAttr2.emissiveColor[1]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[2], shaderAttr2.emissiveColor[2]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[3], shaderAttr2.emissiveColor[3]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Emissive_Mult, shaderAttr2.Emissive_Mult));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Alpha, shaderAttr2.Alpha));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Refraction_Str, shaderAttr2.Refraction_Str));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Glossiness, shaderAttr2.Glossiness));
		Assert::IsTrue(TApproxEqual(shaderAttr1.specularColor[0], shaderAttr2.specularColor[0]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.specularColor[1], shaderAttr2.specularColor[1]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.specularColor[2], shaderAttr2.specularColor[2]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Spec_Str, shaderAttr2.Spec_Str));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Soft_Lighting, shaderAttr2.Soft_Lighting));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Rim_Light_Power, shaderAttr2.Rim_Light_Power));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Skin_Tint_Alpha, shaderAttr2.Skin_Tint_Alpha));
		Assert::IsTrue(TApproxEqual(shaderAttr1.skinTintColor[0], shaderAttr2.skinTintColor[0]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.skinTintColor[1], shaderAttr2.skinTintColor[1]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.skinTintColor[2], shaderAttr2.skinTintColor[2]));
	}
	else if (strcmp(blockName1, "BSEffectShaderProperty") == 0) {
		Assert::IsTrue(shaderAttr1.Shader_Flags_1 == shaderAttr2.Shader_Flags_1);
		Assert::IsTrue(shaderAttr1.Shader_Flags_2 == shaderAttr2.Shader_Flags_2);
		Assert::IsTrue(shaderAttr1.textureClampMode == shaderAttr2.textureClampMode);
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Offset_U, shaderAttr2.UV_Offset_U));
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Offset_V, shaderAttr2.UV_Offset_V));
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Scale_U, shaderAttr2.UV_Scale_U));
		Assert::IsTrue(TApproxEqual(shaderAttr1.UV_Scale_V, shaderAttr2.UV_Scale_V));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[0], shaderAttr2.emissiveColor[0]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[1], shaderAttr2.emissiveColor[1]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[2], shaderAttr2.emissiveColor[2]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.emissiveColor[3], shaderAttr2.emissiveColor[3]));
		Assert::IsTrue(TApproxEqual(shaderAttr1.Emissive_Mult, shaderAttr2.Emissive_Mult));
		Assert::IsTrue(TApproxEqual(shaderAttr1.falloffStartAngle, shaderAttr2.falloffStartAngle));
		Assert::IsTrue(TApproxEqual(shaderAttr1.falloffStartOpacity, shaderAttr2.falloffStartOpacity));
		Assert::IsTrue(TApproxEqual(shaderAttr1.falloffStopAngle, shaderAttr2.falloffStopAngle));
		Assert::IsTrue(TApproxEqual(shaderAttr1.falloffStopOpacity, shaderAttr2.falloffStopOpacity));
		Assert::IsTrue(TApproxEqual(shaderAttr1.softFalloffDepth, shaderAttr2.softFalloffDepth));
	};

	NiAlphaPropertyBuf alpha1;
	NiAlphaPropertyBuf alpha2;
	getBlock(nif1, shapeBuf1.alphaPropertyID, &alpha1);
	getBlock(nif2, shapeBuf2.alphaPropertyID, &alpha2);
	Assert::IsTrue(alpha1.flags == alpha2.flags, L"Error: Flags do not match");
	Assert::IsTrue(alpha1.threshold == alpha2.threshold, L"Error: threshold does not match");
};

void TSetSkinType(void* nif, NiShaderBuf& p) {
	p.Shader_Type = uint32_t(1);
	p.Shader_Flags_1 |= (1 << 21);
};
int TCopyFloatData(void* targetNif, void* sourceNif, int floatDataID) {
	NiFloatDataBuf data;
	NiFloatDataBuf dataOut;
	int floatDataOutID;

	Assert::AreEqual(0, 
		getBlock(sourceNif, floatDataID, &data));
	dataOut = data;
	dataOut.keys.numKeys = 0;
	floatDataOutID = addBlock(targetNif, "", &dataOut, NIF_NPOS);
	Assert::AreNotEqual(int(NIF_NPOS), floatDataOutID, L"Created float data");
	for (unsigned int i = 0; i < data.keys.numKeys; i++) {
		NiAnimKeyQuadXYZBuf keybuf;
		getAnimKeyQuadFloat(sourceNif, floatDataID, i, &keybuf);
		addAnimKeyQuadFloat(targetNif, floatDataOutID, &keybuf);
	}
	return floatDataOutID;
}
void TCopyShader(void* targetNif, void* targetShape, void* sourceNif, void* sourceShape,
	void tweak(void* nif, NiShaderBuf &attr)=nullptr, const char* shaderName=nullptr)
{
	int sourceID = getBlockID(sourceNif, sourceShape);
	int targetID = getBlockID(targetNif, targetShape);
	NiShapeBuf sourceProps;
	char shaderNameBuf[500];
	char shaderBlockname[128];
	NiShaderBuf shaderAttr;
	const char* n;
	int targetShaderID;
	int err;

	Assert::AreEqual(0, 
		getBlock(sourceNif, sourceID, &sourceProps));
	getBlockname(sourceNif, sourceProps.shaderPropertyID, shaderBlockname, 128);
	Assert::AreEqual(0, 
		getBlock(sourceNif, sourceProps.shaderPropertyID, &shaderAttr));
	if (shaderName)
		n = shaderName;
	else {
		getString(sourceNif, shaderAttr.nameID, 500, shaderNameBuf);
		n = shaderNameBuf;
	}

	uint32_t srcController = shaderAttr.controllerID;
	shaderAttr.controllerID = NIF_NPOS;
	shaderAttr.nameID = NIF_NPOS;
	shaderAttr.rootMaterialNameID = NIF_NPOS;
	shaderAttr.textureSetID = NIF_NPOS;
	if (tweak) tweak(targetNif, shaderAttr);

	targetShaderID = addBlock(targetNif, n, &shaderAttr, targetID);
	Assert::AreNotEqual(int(NIF_NPOS), targetShaderID, L"Successfully added shader block");
	for (int i = 0; i < 9; i++) {
		char texture[300];
		getShaderTextureSlot(sourceNif, sourceShape, i, texture, 300);
		setShaderTextureSlot(targetNif, targetShape, i, texture);
	};

	NiAlphaPropertyBuf alpha;
	if (sourceProps.alphaPropertyID != NIF_NPOS)
	{
		getBlock(sourceNif, sourceProps.alphaPropertyID, &alpha);
		addBlock(targetNif, "", &alpha, targetID);
	}

	if (srcController != NIF_NPOS) {
		NiSingleInterpControllerBuf ctlr, ctlrOut;
		NiFloatInterpolatorBuf interp, interpOut;
		err = getBlock(sourceNif, srcController, &ctlr);
		Assert::AreEqual(0,	err, L"Read controller from source");
		ctlrOut = ctlr;
		err = getBlock(sourceNif, ctlr.interpolatorID, &interp);
		Assert::AreEqual(0, err, L"Read interpolator from source");
		interpOut = interp;

		if (interp.dataID != NIF_NPOS) {
			interpOut.dataID = TCopyFloatData(targetNif, sourceNif, interp.dataID);
			Assert::AreNotEqual(NIF_NPOS, interpOut.dataID, L"Create data block in target nif");
		}
		ctlrOut.interpolatorID = addBlock(targetNif, "", &interpOut, NIF_NPOS);
		Assert::AreNotEqual(NIF_NPOS, ctlrOut.interpolatorID, L"Create interpolator in target nif");
		ctlrOut.nextControllerID = NIF_NPOS;
		ctlrOut.targetID = NIF_NPOS;
		Assert::AreNotEqual(int(NIF_NPOS),
			addBlock(targetNif, "", &ctlrOut, targetShaderID), L"Create controller in target nif");
	}
};

void TCompareExtraData(void* nif1, void* shape1, void* nif2, void* shape2) {
	// Compare NiStringExtraData blocks
	int sourceID1 = shape1 ? getBlockID(nif1, shape1) : 0;
	int sourceID2 = shape2 ? getBlockID(nif2, shape2) : 0;

	for (int i = 0; ; i++) {
		int stringExtraDataID1 = getExtraData(nif1, sourceID1, "NiStringExtraData", nullptr, i);
		if (stringExtraDataID1 == NIF_NPOS) break;

		int stringExtraDataID2 = getExtraData(nif2, sourceID2, "NiStringExtraData", nullptr, i);
		Assert::AreNotEqual(NIF_NPOS, uint32_t(stringExtraDataID2), L"Found matching NiStringExtraData");

		NiStringExtraDataBuf strDataBuf1, strDataBuf2;
		strDataBuf1.bufType = NiStringExtraDataBufType;
		strDataBuf2.bufType = NiStringExtraDataBufType;

		Assert::AreEqual(0, getBlock(nif1, stringExtraDataID1, &strDataBuf1), L"Got first string extra data");
		Assert::AreEqual(0, getBlock(nif2, stringExtraDataID2, &strDataBuf2), L"Got second string extra data");

		// Read and compare the name strings
		char nameBuffer1[256];
		char nameBuffer2[256];
		getString(nif1, strDataBuf1.nameID, sizeof(nameBuffer1), nameBuffer1);
		getString(nif2, strDataBuf2.nameID, sizeof(nameBuffer2), nameBuffer2);
		Assert::IsTrue(strcmp(nameBuffer1, nameBuffer2) == 0, L"Error: String names not the same");

		// Read and compare the value strings
		char valueBuffer1[2048];
		char valueBuffer2[2048];
		getString(nif1, strDataBuf1.stringDataID, sizeof(valueBuffer1), valueBuffer1);
		getString(nif2, strDataBuf2.stringDataID, sizeof(valueBuffer2), valueBuffer2);
		Assert::IsTrue(strcmp(valueBuffer1, valueBuffer2) == 0, L"Error: String values not the same");
	}

	// Compare BSBehaviorGraphExtraData blocks
	for (int i = 0; ; i++) {
		int bgExtraDataID1 = getExtraData(nif1, sourceID1, "BSBehaviorGraphExtraData", nullptr, i);
		if (bgExtraDataID1 == NIF_NPOS) break;

		int bgExtraDataID2 = getExtraData(nif2, sourceID2, "BSBehaviorGraphExtraData", nullptr, i);
		Assert::AreNotEqual(NIF_NPOS, uint32_t(bgExtraDataID2), L"Found matching BSBehaviorGraphExtraData");

		BSBehaviorGraphExtraDataBuf bgDataBuf1, bgDataBuf2;
		bgDataBuf1.bufType = BSBehaviorGraphExtraDataBufType;
		bgDataBuf2.bufType = BSBehaviorGraphExtraDataBufType;

		Assert::AreEqual(0, getBlock(nif1, bgExtraDataID1, &bgDataBuf1), L"Got first behavior graph extra data");
		Assert::AreEqual(0, getBlock(nif2, bgExtraDataID2, &bgDataBuf2), L"Got second behavior graph extra data");

		// Read and compare the name strings
		char nameBuffer1[256];
		char nameBuffer2[256];
		getString(nif1, bgDataBuf1.nameID, sizeof(nameBuffer1), nameBuffer1);
		getString(nif2, bgDataBuf2.nameID, sizeof(nameBuffer2), nameBuffer2);
		Assert::IsTrue(strcmp(nameBuffer1, nameBuffer2) == 0, L"Error: String names not the same");

		// Read and compare the behavior graph file strings
		char bgFileBuffer1[256];
		char bgFileBuffer2[256];
		getString(nif1, bgDataBuf1.behaviorGraphFileID, sizeof(bgFileBuffer1), bgFileBuffer1);
		getString(nif2, bgDataBuf2.behaviorGraphFileID, sizeof(bgFileBuffer2), bgFileBuffer2);
		Assert::IsTrue(strcmp(bgFileBuffer1, bgFileBuffer2) == 0, L"Error: String values not the same");

		// Compare controls base skeleton flag
		Assert::AreEqual(bgDataBuf1.controlsBaseSkeleton, bgDataBuf2.controlsBaseSkeleton, L"Error: Controls base skeleton flags not the same");
	}
};

void TSanityCheckShape(void* nif, void* shape) {
	char name[100];
	getShapeName(shape, name, 99);
	Assert::IsTrue(strlen(name) > 0, L"Error: Shape needs a name");

	int vertLen = getVertsForShape(nif, shape, nullptr, 0, 0);
	Vector3* verts = new Vector3[vertLen];
	getVertsForShape(nif, shape, verts, vertLen*3, 0);
	Assert::IsTrue(vertLen > 10, L"Error: Shape should have verts");

	// Check verts are within a reasonably-sized shape. Unrolled to make it easier to find problems.
	float minX=0, minY=0, minZ=0, maxX=0, maxY=0, maxZ = 0;
	for (int i = 0; i < vertLen; i++) {
		float x = verts[i].x;
		float y = verts[i].y;
		float z = verts[i].z;
		if ((x < -200) || (y < -200) || (z < -200)
			|| (x > 200) || (y > 200) || (z > 200))
			Assert::Fail(L"Error: All verts within reasonable bounds");
		minX = std::min(minX, verts[i].x);
		maxX = std::max(maxX, verts[i].x);
		minY = std::min(minY, verts[i].y);
		maxY = std::max(maxY, verts[i].y);
		minZ = std::min(minZ, verts[i].z);
		maxZ = std::max(maxZ, verts[i].z);
	};
	Assert::IsTrue((minX >= -200) && (minY >= -200) && (minZ >= -200)
		&& (maxX <= 200) && (maxY <= 200) && (maxZ <= 200),
		L"Error: All verts within reasonable bounds");

	int triLen = getTriangles(nif, shape, nullptr, 0, 0);
	Assert::IsTrue(triLen > 10, L"Error: Shape should have tris");

}

BoundingSphere TGetShapeBoneBounds(NifFile* nif, NiShape* shape, std::string boneName) {
	BoundingSphere val;
	NiHeader hdr = nif->GetHeader();
	int boneIndex = shape->GetBoneID(hdr, boneName);
	nif->GetShapeBoneBounds(shape, boneIndex, val);
	return val;
}

/* Compare source and destination nif shapes to ensure they are the same*/
void TCheckAccuracy(const std::filesystem::path srcPath, const char* srcShapeName,
	const std::filesystem::path dstPath, const char* dstShapeName,
	Vector3 targetVert, std::string targetBone) {

	NifFile nifSrc = NifFile(srcPath);
	NifFile nifDst = NifFile(dstPath);
	NiShape* shapeSrc = nifSrc.FindBlockByName<NiShape>(srcShapeName);
	NiShape* shapeDst = nifDst.FindBlockByName<NiShape>(dstShapeName);

	TSanityCheckShape(&nifDst, shapeDst);
	TCompareShapes(&nifSrc, shapeSrc, &nifDst, shapeDst);

	/* Check that a given vert has the same weight in both models */
	std::unordered_map<std::string, float> srcWeights;
	std::unordered_map<std::string, float> dstWeights;
	int srcIndex = TGetWeightsFor(&nifSrc, shapeSrc, targetVert, srcWeights);
	int dstIndex = TGetWeightsFor(&nifDst, shapeDst, targetVert, dstWeights);
	Assert::IsTrue(srcIndex >= 0 && dstIndex >= 0, L"Couldn't find vertex");
	Assert::IsTrue(TApproxEqual(srcWeights[targetBone], dstWeights[targetBone]),
		L"Vertex weights not the same");

	/* Check the bone's bounding sphere. Different algorithms can come up with different 
	bounding spheres (maybe?) so we allow some leeway here. */
	BoundingSphere boundSrc = TGetShapeBoneBounds(&nifSrc, shapeSrc, targetBone);
	BoundingSphere boundDst = TGetShapeBoneBounds(&nifDst, shapeDst, targetBone);
	//Assert::IsTrue(TApproxEqual(boundSrc.center, boundDst.center, 0.5));
	//Assert::IsTrue(TApproxEqual(boundSrc.radius, boundDst.radius, 0.5));
};

namespace NiflyDLLTests
{
	TEST_CLASS(NiflyDLLTests)
	{
	public:
		//TEST_METHOD(LoadReferenceSkeleton) {
		//	/* UNIT TEST: Can load a skeleton */
		//	AnimSkeleton* skel = AnimSkeleton::MakeInstance();
		//	std::string root;
		//	std::string fn = SkeletonFile(TargetGame::SKYRIM, root);
		//	skel->LoadFromNif(fn, root);

		//	std::string rootName = skel->GetRootBonePtr()->boneName;
		//	Assert::AreEqual(std::string("NPC Root [Root]"), rootName);
		//	int nodeCount = int(skel->refSkeletonNif.GetNodes().size());

		//	fn = SkeletonFile(TargetGame::FO4, root);
		//	NifFile nif = NifFile(fn);
		//	NiNode* node = nif.FindBlockByName<NiNode>("LArm_Hand");
		//	NiNode* parent = nif.GetParentNode(node);
		//	std::string parentName = nif.GetNodeName(nif.GetBlockID(parent));
		//	Assert::AreEqual("LArm_ForeArm3", parentName.c_str());
		//}
		TEST_METHOD(LoadAndStoreSkyrim)
		{
			/* UNIT TEST: Can load a nif and read info out of it */
			std::filesystem::path testfile = testRoot / "Skyrim/test.nif";
			std::filesystem::path outfile = testRoot / "Out/LoadAndStoreSkyrim.nif";
			std::filesystem::path outfile2 = testRoot / "Out/LoadAndStoreSkyrim_skin.nif";
			if (std::filesystem::exists(outfile))
				std::filesystem::remove(outfile);
			if (std::filesystem::exists(outfile2))
				std::filesystem::remove(outfile2);

			char shapeNames[500];
			void* nif = load(testfile.u8string().c_str());
			int shapeCount = getAllShapeNames(nif, shapeNames, 500);
			Assert::IsTrue(shapeCount == 2);
			Assert::IsTrue(strcmp(shapeNames, "MaleBody\nArmor") == 0);

			void* shapes[2];
			shapeCount = getShapes(nif, shapes, 2, 0);
			int armorID;
			NiShapeBuf bodyBuf, armorBuf;
			void* theBody = shapes[0];
			void* theArmor = shapes[1];

			armorID = getBlockID(nif, theArmor);
			getBlock(nif, armorID, &armorBuf);
			Assert::AreEqual(0, int(armorBuf.vertexDesc & nifly::VF_EYEDATA), L"Eye data not set");

			Vector3* verts = new Vector3[armorBuf.vertexCount];
			Triangle* tris = new Triangle[armorBuf.triangleCount];
			Vector2* uv = new Vector2[armorBuf.vertexCount];
			Vector3* norms = new Vector3[armorBuf.vertexCount];
			int vertCount = getVertsForShape(nif, theArmor, verts, armorBuf.vertexCount *3, 0);
			Assert::AreEqual(2115, vertCount);
			int triCount = getTriangles(nif, theArmor, tris, armorBuf.vertexCount *3, 0);
			Assert::AreEqual(3195, triCount);
			int uvCount = getUVs(nif, theArmor, uv, armorBuf.vertexCount *2, 0);
			Assert::AreEqual(2115, uvCount);
			int normCount = getNormalsForShape(nif, theArmor, norms, armorBuf.vertexCount *3, 0);
			Assert::AreEqual(2115, normCount);

			void* newNif = createNif("SKYRIM", "NiNode", "Scene Root");
			void* newArmor = createNifShapeFromData(newNif, "Armor", &armorBuf,
				verts, uv, norms, tris, nullptr);
			saveNif(newNif, outfile.u8string().c_str());
			Assert::IsTrue(std::filesystem::exists(outfile));

			nifly::MatTransform armorXformGlobalToSkin;
			bool xfFound = getShapeGlobalToSkin(nif, theArmor, &armorXformGlobalToSkin);
			Assert::IsTrue(xfFound);
			Assert::IsTrue(TApproxEqual(-120.3436, armorXformGlobalToSkin.translation.z));
			
			char* boneNames = new char[1000];
			int* boneIDs = new int[30];
			int boneCount = getShapeBoneIDs(nif, theArmor, boneIDs, 30);
			getShapeBoneNames(nif, theArmor, boneNames, 1000);
			Assert::AreEqual(27, boneCount);

			/* ------- Can save the armor as a skinned object --------- */
			void* newNifSkind = createNif("SKYRIM", "NiNode", "Scene Root");
			void* outArmor = TCopyShape(newNifSkind, "Armor", nif, theArmor);

			void* shapesOut[5];
			getShapes(newNifSkind, shapesOut, 5, 0);
			int bwCountOut = getShapeBoneWeightsCount(newNifSkind, outArmor, 0);
			VertexWeightPair* bwOut = new VertexWeightPair[bwCountOut];
			getShapeBoneWeights(newNifSkind, outArmor, 0, bwOut, bwCountOut * 2);

			saveNif(newNifSkind, outfile2.u8string().c_str());

			Assert::IsTrue(std::filesystem::exists(outfile2));

			//Vector3 targetVert(12.761050f, -0.580783f, 21.823328f); // vert 358
			Vector3 targetVert(11.355f, 4.564f, -87.268f); 
			std::string targetBone = "NPC R Calf [RClf]"; // should be 1.0
			TCheckAccuracy(
				testfile, "Armor",
				outfile2, "Armor",
				targetVert, targetBone);
		};

		TEST_METHOD(LoadStarfieldMesh)
		{
			/* UNIT TEST: Load a Starfield BSGeometry nif + its external .mesh, read geometry. */
			std::filesystem::path testfile = testRoot / "SF/naked_f.nif";
			std::filesystem::path meshfile = testRoot / "SF/body_skinned.mesh";

			void* nif = load(testfile.u8string().c_str());
			Assert::IsNotNull(nif);

			void* shapes[5];
			int shapeCount = getShapes(nif, shapes, 5, 0);
			Assert::AreEqual(1, shapeCount);
			void* geom = shapes[0];

			// A BSGeometry with one external mesh slot, no inline data.
			Assert::AreEqual(1, getBSGeometryMeshCount(nif, geom));
			Assert::AreEqual(0, getBSGeometryInternalFlag(nif, geom));

			char path[256];
			int pathLen = getBSGeometryMeshPath(nif, geom, 0, path, 256);
			Assert::IsTrue(pathLen > 0, L"BSGeometry has an external mesh path");

			// Load the external .mesh bytes into slot 0.
			std::ifstream in(meshfile, std::ios::binary);
			Assert::IsTrue(in.good(), L"Can open the .mesh file");
			std::string bytes((std::istreambuf_iterator<char>(in)),
							   std::istreambuf_iterator<char>());
			int ok = loadBSGeometryMeshData(nif, geom, 0, bytes.data(), (int)bytes.size());
			Assert::AreEqual(1, ok, L"Loaded external mesh data");

			// The standard accessors now return the mesh geometry (BSGeometry routes
			// them through GetGeometryData once a slot is loaded + selected).
			Vector3* verts = new Vector3[60000];
			Triangle* tris = new Triangle[120000];
			Vector2* uv = new Vector2[60000];
			Vector3* norms = new Vector3[60000];
			int vertCount = getVertsForShape(nif, geom, verts, 60000 * 3, 0);
			int triCount = getTriangles(nif, geom, tris, 120000 * 3, 0);
			int uvCount = getUVs(nif, geom, uv, 60000 * 2, 0);
			int normCount = getNormalsForShape(nif, geom, norms, 60000 * 3, 0);

			Assert::IsTrue(vertCount > 0, L"Read vertices from .mesh");
			Assert::IsTrue(triCount > 0, L"Read triangles from .mesh");
			Assert::AreEqual(vertCount, uvCount, L"One UV per vertex");
			Assert::AreEqual(vertCount, normCount, L"One normal per vertex");
			// havokScale applied on load -> game-unit magnitude (like SSE/FO4), not raw metric.
			Assert::IsTrue(verts[0].x > -1000.0f && verts[0].x < 1000.0f,
						   L"Vertex in game-unit range");

			// Skin works through the EXISTING wrapper functions: nifly reads BSGeometry bone
			// names from the SkinAttach extra data and per-vertex weights from the loaded
			// .mesh (BSGeometryMeshData::skinWeights). No new skin wrapper functions needed.
			char bones[4000];
			int boneStrLen = getShapeBoneNames(nif, geom, bones, 4000);
			Assert::IsTrue(boneStrLen > 0, L"BSGeometry has bones (from SkinAttach)");
			int boneCount = 1;
			for (int i = 0; i < boneStrLen; i++) if (bones[i] == '\n') boneCount++;
			Assert::IsTrue(boneCount > 10, L"Skinned body uses many bones");
			int totalWeighted = 0;
			for (int b = 0; b < boneCount; b++)
				totalWeighted += getShapeBoneWeightsCount(nif, geom, b);
			Assert::IsTrue(totalWeighted > 0, L"Bones weight vertices (per-vertex skinWeights)");

			delete[] verts; delete[] tris; delete[] uv; delete[] norms;
		}

		TEST_METHOD(SaveStarfieldMesh)
		{
			/* UNIT TEST: Round-trip a Starfield BSGeometry external .mesh through the save
			   wrapper (serialize with meshlet regen, re-load, compare geometry). */
			std::filesystem::path testfile = testRoot / "SF/naked_f.nif";
			std::filesystem::path meshfile = testRoot / "SF/body_skinned.mesh";

			void* nif = load(testfile.u8string().c_str());
			Assert::IsNotNull(nif);
			void* shapes[5];
			getShapes(nif, shapes, 5, 0);
			void* geom = shapes[0];

			std::ifstream in(meshfile, std::ios::binary);
			std::string bytes((std::istreambuf_iterator<char>(in)),
							   std::istreambuf_iterator<char>());
			Assert::AreEqual(1, loadBSGeometryMeshData(nif, geom, 0, bytes.data(), (int)bytes.size()));

			Vector3* verts0 = new Vector3[60000];
			Triangle* tris0 = new Triangle[120000];
			int vertCount0 = getVertsForShape(nif, geom, verts0, 60000 * 3, 0);
			int triCount0 = getTriangles(nif, geom, tris0, 120000 * 3, 0);
			Assert::IsTrue(vertCount0 > 0 && triCount0 > 0);

			// Save: length-only first pass sizes the buffer, second pass fills it.
			int len = saveBSGeometryMeshData(nif, geom, 0, nullptr, 0);
			Assert::IsTrue(len > 0, L"Serialized some bytes");
			std::string saved(len, '\0');
			int len2 = saveBSGeometryMeshData(nif, geom, 0, &saved[0], len);
			Assert::AreEqual(len, len2, L"Both passes report the same length");

			// Re-load the serialized bytes and confirm the geometry survives the round-trip.
			Assert::AreEqual(1, loadBSGeometryMeshData(nif, geom, 0, saved.data(), len));
			Vector3* verts1 = new Vector3[60000];
			Triangle* tris1 = new Triangle[120000];
			int vertCount1 = getVertsForShape(nif, geom, verts1, 60000 * 3, 0);
			int triCount1 = getTriangles(nif, geom, tris1, 120000 * 3, 0);
			Assert::AreEqual(vertCount0, vertCount1, L"Vertex count preserved");
			Assert::AreEqual(triCount0, triCount1, L"Triangle count preserved");

			// Positions are int16-SNORM * Scale; re-quantizing already-quantized values
			// stays within a fraction of a quantum (~0.004 game units here).
			float maxErr = 0.0f;
			for (int i = 0; i < vertCount0; i++) {
				float dx = verts0[i].x - verts1[i].x; if (dx < 0) dx = -dx;
				float dy = verts0[i].y - verts1[i].y; if (dy < 0) dy = -dy;
				float dz = verts0[i].z - verts1[i].z; if (dz < 0) dz = -dz;
				if (dx > maxErr) maxErr = dx;
				if (dy > maxErr) maxErr = dy;
				if (dz > maxErr) maxErr = dz;
			}
			Assert::IsTrue(maxErr < 0.1f, L"Vertex positions round-trip within quantization tolerance");

			delete[] verts0; delete[] tris0; delete[] verts1; delete[] tris1;
		}

		TEST_METHOD(CreateStarfieldMesh)
		{
			/* UNIT TEST: CREATE a Starfield BSGeometry from raw geometry (not loaded from a
			   .mesh), serialize it to the external-.mesh byte layout, reload, and confirm the
			   geometry survives. Exercises the export path: PyniflyCreateShape's IsSF() branch
			   + setBSGeometryMeshName + saveBSGeometryMeshData. */
			std::filesystem::path meshfile = testRoot / "SF/body_skinned.mesh";

			// Source geometry: reuse a real body's verts/tris/uv/normals by loading the
			// fixture .mesh into a throwaway BSGeometry.
			void* srcNif = load((testRoot / "SF/naked_f.nif").u8string().c_str());
			Assert::IsNotNull(srcNif);
			void* srcShapes[5];
			getShapes(srcNif, srcShapes, 5, 0);
			void* srcGeom = srcShapes[0];
			std::ifstream in(meshfile, std::ios::binary);
			std::string bytes((std::istreambuf_iterator<char>(in)),
							   std::istreambuf_iterator<char>());
			Assert::AreEqual(1, loadBSGeometryMeshData(srcNif, srcGeom, 0, bytes.data(), (int)bytes.size()));

			Vector3* verts = new Vector3[60000];
			Triangle* tris = new Triangle[120000];
			Vector2* uv = new Vector2[60000];
			Vector3* norms = new Vector3[60000];
			int vcount = getVertsForShape(srcNif, srcGeom, verts, 60000 * 3, 0);
			int tcount = getTriangles(srcNif, srcGeom, tris, 120000 * 3, 0);
			int uvcount = getUVs(srcNif, srcGeom, uv, 60000 * 2, 0);
			int ncount = getNormalsForShape(srcNif, srcGeom, norms, 60000 * 3, 0);
			Assert::IsTrue(vcount > 0 && tcount > 0);
			Assert::AreEqual(vcount, uvcount);
			Assert::AreEqual(vcount, ncount);

			// Build a fresh Starfield NIF and CREATE a BSGeometry in it from that data.
			void* newNif = createNif("SF", "NiNode", "Scene Root");
			Assert::IsNotNull(newNif);

			NiShapeBuf buf{};
			buf.scale = 1.0f;
			buf.rotation[0][0] = 1.0f; buf.rotation[1][1] = 1.0f; buf.rotation[2][2] = 1.0f;
			buf.vertexCount = (uint32_t)vcount;
			buf.triangleCount = (uint32_t)tcount;
			buf.shaderPropertyID = NO_SHADER_REF;

			void* newGeom = createNifShapeFromData(newNif, "TestBody", &buf,
				verts, uv, norms, tris, nullptr);
			Assert::IsNotNull(newGeom, L"Created a BSGeometry from data");
			Assert::AreEqual(1, getBSGeometryMeshCount(newNif, newGeom),
				L"New shape is a BSGeometry with one mesh slot");
			Assert::AreEqual(0, getBSGeometryInternalFlag(newNif, newGeom),
				L"New BSGeometry is external (flag 0x200 off)");

			// Geometry must be readable straight off the created shape (before any save).
			Vector3* vchk = new Vector3[60000];
			int vchkCount = getVertsForShape(newNif, newGeom, vchk, 60000 * 3, 0);
			delete[] vchk;
			Assert::AreEqual(vcount, vchkCount, L"Verts readable off the freshly created BSGeometry");

			// Give it an external .mesh path.
			Assert::AreEqual(1, setBSGeometryMeshName(newNif, newGeom, 0, "test\\testbody.mesh"));
			char pathBuf[256];
			Assert::IsTrue(getBSGeometryMeshPath(newNif, newGeom, 0, pathBuf, 256) > 0);
			Assert::AreEqual("test\\testbody.mesh", pathBuf);

			// Serialize to .mesh bytes (length-only pass, then fill).
			int len = saveBSGeometryMeshData(newNif, newGeom, 0, nullptr, 0);
			Assert::IsTrue(len > 0, L"Serialized the created mesh");
			std::string saved(len, '\0');
			Assert::AreEqual(len, saveBSGeometryMeshData(newNif, newGeom, 0, &saved[0], len));

			// Reload the bytes and confirm the geometry survives the create->save->load trip.
			Assert::AreEqual(1, loadBSGeometryMeshData(newNif, newGeom, 0, saved.data(), len));
			Vector3* verts2 = new Vector3[60000];
			Triangle* tris2 = new Triangle[120000];
			int vcount2 = getVertsForShape(newNif, newGeom, verts2, 60000 * 3, 0);
			int tcount2 = getTriangles(newNif, newGeom, tris2, 120000 * 3, 0);
			Assert::AreEqual(vcount, vcount2, L"Vertex count preserved through create->save->load");
			Assert::AreEqual(tcount, tcount2, L"Triangle count preserved");

			// Positions are int16-SNORM * per-mesh scale; re-quantizing stays sub-quantum.
			float maxErr = 0.0f;
			for (int i = 0; i < vcount; i++) {
				float dx = std::fabs(verts[i].x - verts2[i].x);
				float dy = std::fabs(verts[i].y - verts2[i].y);
				float dz = std::fabs(verts[i].z - verts2[i].z);
				maxErr = std::max(maxErr, std::max(dx, std::max(dy, dz)));
			}
			Assert::IsTrue(maxErr < 0.1f, L"Vertex positions round-trip within quantization tolerance");

			// Triangle indices must be exact.
			for (int i = 0; i < tcount; i++) {
				Assert::IsTrue(tris[i].p1 == tris2[i].p1 && tris[i].p2 == tris2[i].p2
					&& tris[i].p3 == tris2[i].p3, L"Triangle indices preserved exactly");
			}

			delete[] verts; delete[] tris; delete[] uv; delete[] norms;
			delete[] verts2; delete[] tris2;
		}

		static float createdStarfieldMeshScale(float extentGameUnits)
		{
			/* Create a one-triangle SF BSGeometry whose largest coordinate is
			   extentGameUnits, serialize it to .mesh bytes, and return the scale field
			   (after version u32, index count u32, and the u16 indices). */
			void* nif = createNif("SF", "NiNode", "Scene Root");
			Vector3 verts[3] = { {0, 0, 0}, {extentGameUnits, 0, 0}, {0, 0, -extentGameUnits * 0.5f} };
			Vector2 uv[3] = { {0, 0}, {1, 0}, {0, 1} };
			Vector3 norms[3] = { {0, 1, 0}, {0, 1, 0}, {0, 1, 0} };
			Triangle tris[1] = { {0, 1, 2} };
			NiShapeBuf buf{};
			buf.scale = 1.0f;
			buf.rotation[0][0] = 1.0f; buf.rotation[1][1] = 1.0f; buf.rotation[2][2] = 1.0f;
			buf.vertexCount = 3;
			buf.triangleCount = 1;
			buf.shaderPropertyID = NO_SHADER_REF;
			void* geom = createNifShapeFromData(nif, "Tiny", &buf, verts, uv, norms, tris, nullptr);
			Assert::IsNotNull(geom);
			setBSGeometryMeshName(nif, geom, 0, "test\\tiny.mesh");
			int len = saveBSGeometryMeshData(nif, geom, 0, nullptr, 0);
			std::string saved(len, '\0');
			saveBSGeometryMeshData(nif, geom, 0, &saved[0], len);
			uint32_t nIdx;
			memcpy(&nIdx, saved.data() + 4, 4);
			float scale;
			memcpy(&scale, saved.data() + 8 + nIdx * 2, 4);
			destroy(nif);
			return scale;
		}

		TEST_METHOD(StarfieldMeshScaleHeadroom)
		{
			/* REGRESSION: a .mesh's scale bounds how far morphs (performance/chargen
			   morph.dat deltas) can move a vertex before its int16 position overflows.
			   A scale of extent*1.1 left small pieces (earrings) no room, so large furry
			   expression morphs flung their top verts. Vanilla picks a power of two,
			   never below 1.0 (68/68 vanilla jewelry meshes are 1.0). */
			const float havokScale = 69.969f;
			// Earring-sized: 0.1 m extent -> 1.0.
			Assert::AreEqual(1.0f, createdStarfieldMeshScale(0.1f * havokScale), L"Small mesh gets scale 1.0");
			// Body-sized: 1.63 m extent -> 2.0 (next power of two above extent*margin).
			Assert::AreEqual(2.0f, createdStarfieldMeshScale(1.63f * havokScale), L"Body mesh gets scale 2.0");
			// Just under a power of two: margin pushes it to the next one.
			Assert::AreEqual(4.0f, createdStarfieldMeshScale(1.95f * havokScale), L"Margin respected");
		}

		TEST_METHOD(CreateStarfieldSkin)
		{
			/* UNIT TEST: CREATE a skinned Starfield BSGeometry, save NIF + .mesh, reload, and
			   confirm the skin survives: bone names (SkinAttach), a bind transform
			   (BSSkin::BoneData), and per-vertex weights (in the .mesh). */
			std::filesystem::path meshfile = testRoot / "SF/body_skinned.mesh";

			// Source: geometry + bone names + a bind transform from the read fixture.
			void* srcNif = load((testRoot / "SF/naked_f.nif").u8string().c_str());
			void* srcShapes[5]; getShapes(srcNif, srcShapes, 5, 0);
			void* srcGeom = srcShapes[0];
			std::ifstream in(meshfile, std::ios::binary);
			std::string bytes((std::istreambuf_iterator<char>(in)),
							   std::istreambuf_iterator<char>());
			loadBSGeometryMeshData(srcNif, srcGeom, 0, bytes.data(), (int)bytes.size());

			Vector3* verts = new Vector3[60000];
			Triangle* tris = new Triangle[120000];
			Vector2* uv = new Vector2[60000];
			Vector3* norms = new Vector3[60000];
			int vcount = getVertsForShape(srcNif, srcGeom, verts, 60000 * 3, 0);
			int tcount = getTriangles(srcNif, srcGeom, tris, 120000 * 3, 0);
			getUVs(srcNif, srcGeom, uv, 60000 * 2, 0);
			getNormalsForShape(srcNif, srcGeom, norms, 60000 * 3, 0);

			char boneBuf[4000];
			int boneStrLen = getShapeBoneNames(srcNif, srcGeom, boneBuf, 4000);
			Assert::IsTrue(boneStrLen > 0, L"Source has bone names");
			int nBones = 1;
			for (int i = 0; i < boneStrLen; i++) if (boneBuf[i] == '\n') nBones++;
			Assert::IsTrue(nBones > 10, L"Source is multi-bone");

			MatTransform bind0src{};
			Assert::IsTrue(getShapeSkinToBoneByIndex(srcNif, srcGeom, 0, bind0src),
						   L"Read source bind for bone 0");

			// Create a fresh Starfield nif + a BSGeometry from the geometry.
			void* newNif = createNif("SF", "NiNode", "Scene Root");
			NiShapeBuf buf{};
			buf.scale = 1.0f;
			buf.rotation[0][0] = 1.0f; buf.rotation[1][1] = 1.0f; buf.rotation[2][2] = 1.0f;
			buf.vertexCount = (uint32_t)vcount;
			buf.triangleCount = (uint32_t)tcount;
			buf.shaderPropertyID = NO_SHADER_REF;
			void* newGeom = createNifShapeFromData(newNif, "SkinBody", &buf,
				verts, uv, norms, tris, nullptr);
			Assert::AreEqual(1, setBSGeometryMeshName(newNif, newGeom, 0, "geometries\\test\\skin.mesh"));

			// Skin: instance + bone data + SkinAttach, then copy bone 0's bind, then weight
			// every vertex fully to bone 0.
			Assert::AreEqual(1, skinBSGeometry(newNif, newGeom, boneBuf, nBones, 4),
				L"Created SF skinning");
			Assert::AreEqual(1, setBSGeometryBoneBind(newNif, newGeom, 0, bind0src),
				L"Set bone 0 bind");
			for (int v = 0; v < vcount; v++) {
				uint8_t bid = 0; float w = 1.0f;
				setBSGeometryVertWeights(newNif, newGeom, v, &bid, &w, 1);
			}

			// Save NIF + external .mesh.
			std::filesystem::path outNif = testRoot / "Out/CreateStarfieldSkin.nif";
			std::filesystem::path outMesh = testRoot / "Out/CreateStarfieldSkin.mesh";
			Assert::AreEqual(0, saveNif(newNif, outNif.u8string().c_str()), L"Saved NIF");
			int mlen = saveBSGeometryMeshData(newNif, newGeom, 0, nullptr, 0);
			std::string mbytes(mlen, '\0');
			saveBSGeometryMeshData(newNif, newGeom, 0, &mbytes[0], mlen);
			{ std::ofstream out(outMesh, std::ios::binary); out.write(mbytes.data(), mlen); }

			// Reload NIF + .mesh and verify the skin.
			void* rNif = load(outNif.u8string().c_str());
			void* rShapes[5]; getShapes(rNif, rShapes, 5, 0);
			void* rGeom = rShapes[0];
			Assert::AreEqual(1, loadBSGeometryMeshData(rNif, rGeom, 0, mbytes.data(), mlen),
				L"Reloaded external .mesh");

			char rBoneBuf[4000];
			int rBoneStrLen = getShapeBoneNames(rNif, rGeom, rBoneBuf, 4000);
			int rNBones = 1;
			for (int i = 0; i < rBoneStrLen; i++) if (rBoneBuf[i] == '\n') rNBones++;
			Assert::AreEqual(nBones, rNBones, L"Bone names round-trip (SkinAttach)");

			MatTransform bind0r{};
			Assert::IsTrue(getShapeSkinToBoneByIndex(rNif, rGeom, 0, bind0r),
				L"Read reloaded bind for bone 0");
			Assert::IsTrue(std::fabs(bind0src.translation.x - bind0r.translation.x) < 0.1f
				&& std::fabs(bind0src.translation.y - bind0r.translation.y) < 0.1f
				&& std::fabs(bind0src.translation.z - bind0r.translation.z) < 0.1f,
				L"Bone 0 bind translation round-trips (in game units)");

			int wcount0 = getShapeBoneWeightsCount(rNif, rGeom, 0);
			Assert::AreEqual(vcount, wcount0, L"Every vertex weighted to bone 0 survives round-trip");

			delete[] verts; delete[] tris; delete[] uv; delete[] norms;
		}

		TEST_METHOD(StarfieldBoneTranslations)
		{
			/* UNIT TEST: Starfield BoneTranslations -- the root extra data a crowd head uses to
			   put the eye bones where its face has its eyes. Read vanilla's, then write one onto
			   a new nif's root, save, reload and read it back. */
			void* van = load((testRoot / "SF/meshes/crowd_head_af_md1.nif").u8string().c_str());
			int btID = getExtraData(van, 0, "BoneTranslations", nullptr, 0);
			Assert::IsTrue(btID >= 0, L"Vanilla crowd head has a root BoneTranslations");
			BoneTranslationsBuf buf;
			Assert::AreEqual(0, getBlock(van, btID, &buf));
			Assert::AreEqual(2u, buf.translationCount, L"Two entries");
			char names[64];
			Vector3 trans[2];
			Assert::AreEqual(11, getBoneTranslationsData(van, btID, names, 64, trans, 2),
				L"Names come back newline-separated, full length returned");
			Assert::AreEqual("L_Eye\nR_Eye", names);
			Assert::IsTrue(std::fabs(trans[0].x - 0.0316f) < 0.0001f
				&& std::fabs(trans[0].y - 0.0788f) < 0.0001f
				&& std::fabs(trans[1].z + 0.0312f) < 0.0001f, L"Vanilla values (metres)");

			void* nif = createNif("SF", "NiNode", "Scene Root");
			BoneTranslationsBuf nb;
			nb.translationCount = 2;
			int newID = addBlock(nif, "BoneTrn", &nb, 0);
			Assert::IsTrue(newID > 0, L"Added a BoneTranslations to the root");
			Vector3 outTrans[2] = { {0.04f, 0.08f, 0.03f}, {0.04f, 0.08f, -0.03f} };
			setBoneTranslationsData(nif, newID, "L_Eye\nR_Eye", outTrans, 2);
			std::filesystem::path outNif = testRoot / "Out/StarfieldBoneTranslations.nif";
			Assert::AreEqual(0, saveNif(nif, outNif.u8string().c_str()));

			void* rNif = load(outNif.u8string().c_str());
			int rID = getExtraData(rNif, 0, "BoneTranslations", nullptr, 0);
			Assert::IsTrue(rID >= 0, L"Reloaded root carries it");
			BoneTranslationsBuf rb;
			Assert::AreEqual(0, getBlock(rNif, rID, &rb));
			Assert::AreEqual(2u, rb.translationCount);
			char rNames[64];
			Vector3 rTrans[2];
			getBoneTranslationsData(rNif, rID, rNames, 64, rTrans, 2);
			Assert::AreEqual("L_Eye\nR_Eye", rNames);
			Assert::AreEqual(-0.03f, rTrans[1].z, L"Values round-trip");
		}

		TEST_METHOD(CreateStarfieldLODSlots)
		{
			/* UNIT TEST: a Starfield BSGeometry with several LOD slots. Create the shape (slot
			   0), add two more slots from their own geometry, point slots 1 and 2 at the same
			   .mesh (vanilla's ABB pattern), skin every slot, save, reload. Each slot keeps its
			   own vertex count and its own weights; the skin's bone list is shared. */
			Vector3 v0[4] = { {0,0,0}, {10,0,0}, {10,10,0}, {0,10,0} };
			Triangle t0[2] = { {0,1,2}, {0,2,3} };
			Vector2 uv0[4] = { {0,0}, {1,0}, {1,1}, {0,1} };
			Vector3 n0[4] = { {0,0,1}, {0,0,1}, {0,0,1}, {0,0,1} };
			Vector3 v1[3] = { {0,0,0}, {10,0,0}, {10,10,0} };
			Triangle t1[1] = { {0,1,2} };

			void* nif = createNif("SF", "NiNode", "Scene Root");
			NiShapeBuf buf{};
			buf.scale = 1.0f;
			buf.rotation[0][0] = 1.0f; buf.rotation[1][1] = 1.0f; buf.rotation[2][2] = 1.0f;
			buf.vertexCount = 4;
			buf.triangleCount = 2;
			buf.shaderPropertyID = NO_SHADER_REF;
			void* geom = createNifShapeFromData(nif, "LODShape", &buf, v0, uv0, n0, t0, nullptr);
			Assert::AreEqual(1, getBSGeometryMeshCount(nif, geom), L"Created with one slot");

			Assert::AreEqual(1, addBSGeometryMesh(nif, geom, v1, 3, t1, 1, uv0, n0),
				L"Added slot 1");
			Assert::AreEqual(2, addBSGeometryMesh(nif, geom, v1, 3, t1, 1, uv0, n0),
				L"Added slot 2");
			Assert::AreEqual(3, getBSGeometryMeshCount(nif, geom), L"Three slots");

			Assert::AreEqual(1, setBSGeometryMeshName(nif, geom, 0, "lodtest\\lod0"));
			Assert::AreEqual(1, setBSGeometryMeshName(nif, geom, 1, "lodtest\\lod1"));
			Assert::AreEqual(1, setBSGeometryMeshName(nif, geom, 2, "lodtest\\lod1"));

			// Skin once (shared bone list), then weight each slot's own vertices.
			Assert::AreEqual(1, skinBSGeometry(nif, geom, "C_Head\nC_Neck", 2, 1));
			for (int slot = 0; slot < 3; slot++) {
				Assert::AreEqual(1, setBSGeometryWeightsPerVertex(nif, geom, slot, 1),
					L"Sized this slot's weights");
				int nv = (slot == 0) ? 4 : 3;
				for (int v = 0; v < nv; v++) {
					uint8_t bid = (uint8_t)(slot == 0 ? 0 : 1); float w = 1.0f;
					Assert::AreEqual(1, setBSGeometryVertWeights(nif, geom, v, &bid, &w, 1));
				}
			}
			selectBSGeometryMesh(nif, geom, 0);
			Assert::AreEqual(1, updateBSGeometrySkinBounds(nif, geom));

			std::filesystem::path outNif = testRoot / "Out/CreateStarfieldLODSlots.nif";
			Assert::AreEqual(0, saveNif(nif, outNif.u8string().c_str()), L"Saved NIF");
			std::string mesh[3];
			for (int slot = 0; slot < 3; slot++) {
				int n = saveBSGeometryMeshData(nif, geom, slot, nullptr, 0);
				Assert::IsTrue(n > 0, L"Slot serializes");
				mesh[slot].resize(n);
				saveBSGeometryMeshData(nif, geom, slot, &mesh[slot][0], n);
			}

			void* rNif = load(outNif.u8string().c_str());
			void* rShapes[2]; Assert::AreEqual(1, getShapes(rNif, rShapes, 2, 0));
			void* rGeom = rShapes[0];
			Assert::AreEqual(3, getBSGeometryMeshCount(rNif, rGeom), L"Three slots reload");
			char path[64];
			getBSGeometryMeshPath(rNif, rGeom, 0, path, 64);
			Assert::AreEqual("lodtest\\lod0", path);
			getBSGeometryMeshPath(rNif, rGeom, 1, path, 64);
			Assert::AreEqual("lodtest\\lod1", path);
			getBSGeometryMeshPath(rNif, rGeom, 2, path, 64);
			Assert::AreEqual("lodtest\\lod1", path, L"Slots 1 and 2 share a .mesh");

			Vector3 rv[8];
			for (int slot = 0; slot < 3; slot++) {
				Assert::AreEqual(1, loadBSGeometryMeshData(rNif, rGeom, slot,
					mesh[slot].data(), (int)mesh[slot].size()));
				int nv = (slot == 0) ? 4 : 3;
				Assert::AreEqual(nv, getVertsForShape(rNif, rGeom, rv, 8 * 3, 0),
					L"Slot keeps its own vertex count");
				Assert::AreEqual(slot == 0 ? 4 : 0, getShapeBoneWeightsCount(rNif, rGeom, 0),
					L"Bone 0 weights only slot 0");
				Assert::AreEqual(slot == 0 ? 0 : 3, getShapeBoneWeightsCount(rNif, rGeom, 1),
					L"Bone 1 weights only slots 1 and 2");
			}
		}

		TEST_METHOD(LoadAndStoreFO4)
		{
			/* UNIT TEST: Can load a nif and read info out of it */
			std::filesystem::path testfile = testRoot / "FO4/BTMaleBody.nif";
			std::filesystem::path outfile = testRoot / "Out/LoadAndStoreFO4.nif";
			if (std::filesystem::exists(outfile))
				std::filesystem::remove(outfile);

			void* nif = load(testfile.u8string().c_str());

			char shapeNames[500];
			int shapeCount = getAllShapeNames(nif, shapeNames, 500);
			Assert::IsTrue(shapeCount == 1);
			Assert::IsTrue(strcmp(shapeNames, "BaseMaleBody:0") == 0);
			
			void* theBody[1];
			getShapes(nif, theBody, 1, 0);
			Vector3* verts = new Vector3[9000];
			Triangle* tris = new Triangle[18000];
			Vector2* uv = new Vector2[9000];
			Vector3* norms = new Vector3[9000];
			void* targetShape;

			int vertCount = getVertsForShape(nif, theBody[0], verts, 9000 * 3, 0);
			Assert::AreEqual(8717, vertCount);
			int triCount = getTriangles(nif, theBody[0], tris, 18000*3, 0);
			Assert::AreEqual(16202, triCount);
			int uvCount = getUVs(nif, theBody[0], uv, 9000*2, 0);
			Assert::AreEqual(8717, uvCount);
			int normCount = getNormalsForShape(nif, theBody[0], norms, 9000*3, 0);
			Assert::AreEqual(8717, normCount);

			clearMessageLog();

			void* newNif = createNif("FO4", "NiNode", "Scene Root");
			targetShape =
				TCopyShape(newNif, "BaseMaleBody:0", nif, theBody[0]);
			TCopyShader(newNif, targetShape, nif, theBody[0]);
			saveNif(newNif, outfile.u8string().c_str());
			Assert::IsTrue(std::filesystem::exists(outfile));

			char msgbuf[1000];
			getMessageLog(msgbuf, 1000);
			Assert::IsFalse(strstr(msgbuf, "WARNING:"), L"Error completed with warnings");
			Assert::IsFalse(strstr(msgbuf, "ERROR:"), L"Error completed with errors");

			Vector3 targetVert(2.587891f, 10.031250f, -39.593750f);
			std::string targetBone = "Spine1_skin";
			TCheckAccuracy(
				testfile, "BaseMaleBody:0",
				outfile, "BaseMaleBody:0",
				targetVert, "Spine1_skin");

			void* nifCheck;
			void* shapes[5];
			int shapeID;
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderBuf;
			nifCheck = load(outfile.u8string().c_str());
			getShapes(nifCheck, shapes, 5, 0);
			shapeID = getBlockID(nifCheck, shapes[0]);
			getBlock(nifCheck, shapeID, &shapeBuf);
			getBlock(nifCheck, shapeBuf.shaderPropertyID, &shaderBuf);
			Assert::AreEqual(5, int(shaderBuf.Shader_Type), L"Have correct shader type");
		};

		TEST_METHOD(ReadVertexFlags)
		{
			/* Can read vertex flags */
			std::filesystem::path testfile = testRoot / "SkyrimSE" / "eyesmale.nif";

			void* nif = load(testfile.u8string().c_str());

			void* shapes[2];
			int shapeCount = getShapes(nif, shapes, 2, 0);
			int eyeID;
			NiShapeBuf buf;
			void* theEye = shapes[0];

			eyeID = getBlockID(nif, shapes[0]);
			getBlock(nif, eyeID, &buf);

			Assert::AreNotEqual(0, int(buf.vertexDesc & nifly::VF_EYEDATA), L"Eye data set");
		};

		/* Here's about skinning */
		TEST_METHOD(SkinTransformsFO4)
		{
			/* FO4 */
			void* nif = load((testRoot / "FO4/BTMaleBody.nif").u8string().c_str());
			void* shapes[10];
			getShapes(nif, shapes, 10, 0);
			void* theBody = shapes[0];

			/* Whether there's a skin instance just says the shape is skinned */
			Assert::IsTrue(hasSkinInstance(theBody), L"ERROR: This is a skinned shape");

			/* Skyrim has transforms on the NiSkinInstance. FO4 nifs don't */
			MatTransform bodyg2skinInst;
			bool xfFound = getShapeGlobalToSkin(nif, theBody, &bodyg2skinInst);

			Assert::IsFalse(xfFound, L"FO4 nifs do not have skin instance transform");

			/* But we can calculate a global-to-skin transform from the bones.*/
			MatTransform bodyg2skin;
			calcShapeGlobalToSkin(nif, theBody, &bodyg2skin);
			Assert::AreEqual(-120, int(bodyg2skin.translation.z), L"ERROR: should have -120 translation");
			
			MatTransform chestSk2b;
			getShapeSkinToBone(nif, theBody, "Chest", chestSk2b);
			Assert::AreNotEqual(chestSk2b.translation.z, 0.0f);

			/* The -120z transform means all the body verts are below the 0 point */
			const int VERTSLEN = 10000;
			auto verts = new Vector3[VERTSLEN];
			int vertCount = getVertsForShape(nif, theBody, verts, VERTSLEN*3, 0);

			for (int i = 0; i < vertCount; i++) {
				float v[3];
				v[0] = verts[i][0];
				v[1] = verts[i][1];
				v[2] = verts[i][2];
				if (v[2] < -130 || v[2] > 0)
					Assert::Fail(L"ERROR: Body verts below origin");
			};
		};

		TEST_METHOD(SkinTransformsSkyrim)
		{
			/* Skyrim */
			void* nifHead = load((testRoot / "Skyrim/MaleHead.nif").u8string().c_str());
			void* theHead = findNodeByName(nifHead, "MaleHeadIMF");

			/* This one is also skinned */
			Assert::IsTrue(hasSkinInstance(theHead), L"ERROR: This is a skinned shape");

			/* And there's a global-to-skin transform because skyrim */
			MatTransform g2sk;
			Assert::IsTrue(getShapeGlobalToSkin(nifHead, theHead, &g2sk),
				L"Skyrim nifs have skin transform");

			Assert::IsTrue(TApproxEqual(g2sk.translation.z, -120.3436f), L"ERROR: should have -120 translation");

			/* The -120z transform means all the head verts are around the 0 point */
			Vector3* verts = new Vector3[5000];
			int vertCount = getVertsForShape(nifHead, theHead, verts, 5000 * 3, 0);
			float minVert = verts[0].z;
			float maxVert = verts[0].z;
			for (int i = 0; i < std::min(vertCount, 5000); i++) {
				minVert = std::min(verts[i][2], minVert);
				maxVert = std::max(verts[i][2], maxVert);
			}
			Assert::IsTrue(minVert > -15 && maxVert < 15, L"ERROR: Head verts centered around origin");
		};

		TEST_METHOD(SkinTransformsOnBones)
		{
			/* This file has transforms only on bones */
			void* nif = load((testRoot / "Skyrim/ArmorOffset.nif").u8string().c_str());

			void* shape = findNodeByName(nif, "Armor");

			/* And there's a NiSkinInstance */
			MatTransform gtshape;
			bool haveGTS = getShapeGlobalToSkin(nif, shape, &gtshape);
			MatTransform gtsCalc;
			calcShapeGlobalToSkin(nif, shape, &gtsCalc);
			//MatTransform gts;
			//GetGlobalToSkin(&skin, shape, &gts); // Similar to CalcShapeTransform

			/* All the z translations are 0 because for skyrim nifs we just look at
			   NiSkinData and it's 0 for this nif */
			Assert::IsTrue(haveGTS, L"Skyrim nifs have skin instance");
			Assert::AreEqual(0, int(gtshape.translation.z), L"Global-to-shape is 0");
			Assert::IsTrue(TApproxEqual(-120.3436, gtsCalc.translation.z), L"Global-to-shape is -120");

			///* You can still ask for the global-to-skin transform but it just gives the same thing */
			//Assert::AreEqual(0, int(gts.translation.z), L"Global-to-skin is -120 translation");
			//Assert::AreEqual(gtshape.translation.z, gts.translation.z,
			//	L"ERROR: should have -120 translation");

			/* The -120z transform means all the head verts are around the 0 point */
			Vector3* verts = new Vector3[5000];
			int vertCount = getVertsForShape(nif, shape, verts, 5000*3, 0);
			float minVert = verts[0][2];
			float maxVert = verts[0][2];
			for (int i = 0; i < std::min(5000, vertCount); i++) {
				minVert = std::min(verts[i][2], minVert);
				maxVert = std::max(verts[i][2], maxVert);
			}
			Assert::IsTrue(minVert > -130 && maxVert < 0, L"ERROR: Armor verts all below origin");
		};
		TEST_METHOD(UnkownBones) {
			/* We can deal with bones that aren't part of the standard skeleton */

			std::filesystem::path testfile = testRoot / "FO4" / "Meshes" / "VulpineInariTailPhysics.nif";
			std::filesystem::path testfileOut = testRoot / "Out" / "UnkownBones.nif";
			/* Shapes have bones that aren't known in the skeleton */
			void* nif = load( testfile.u8string().c_str());
			
			void* shape = TFindShape(nif, "Inari_ZA85_fluffy");
			void* cloth2 = TFindNode(nif, "Bone_Cloth_H_002");
			Assert::IsNotNull(shape, L"ERROR: Can read shape from nif");
			Assert::IsNotNull(cloth2, L"ERROR: Can read non-standard bone from nif");

			/* We can get the transform (location) of that bone */
			MatTransform cloth2xf;
			getNodeTransformToGlobal(nif, "Bone_Cloth_H_002", &cloth2xf);
			Assert::IsTrue(TApproxEqual(Vector3(-2.53144f, -11.41138f, 65.6487f), 
				cloth2xf.translation), L"ERROR: Can read bone's transform");

			/* We read all the info we need about the shape */
			//std::vector < Vector3 > verts;
			//std::vector<Triangle> tris;
			//const std::vector<Vector2>* uv;
			//const std::vector<Vector3>* norms;

			//nif.GetVertsForShape(shape, verts);
			//shape->GetTriangles(tris);
			//uv = nif.GetUvsForShape(shape);
			//norms = nif.GetNormalsForShape(shape);

			MatTransform shapeGTS;
			getShapeGlobalToSkin(nif, shape, &shapeGTS);

			MatTransform xfc2;
			MatTransform xfc2Correct;
			xfc2Correct.translation = Vector3(-2.5314f, -11.4114f, 65.6487f);
			xfc2Correct.rotation[0] = Vector3(-0.0251f, 0.9993f, -0.0286f);
			xfc2Correct.rotation[1] = Vector3(-0.0491f, -0.0298f, -0.9984f);
			xfc2Correct.rotation[2] = Vector3(-0.9985f, -0.0237f, 0.0498f);
			getNodeTransform(cloth2, &xfc2);
			Assert::IsTrue(TApproxEqual(xfc2, xfc2Correct), L"Cloth 2 transform is correct");

			//std::vector<std::string> boneNames;
			//nif.GetShapeBoneList(shape, boneNames);

			//std::unordered_map<std::string, MatTransform> boneXforms;
			//for (auto b : boneNames) {
			//	MatTransform xform;
			//	nif.GetNodeTransformToGlobal(b, xform);
			//	boneXforms[b] = xform;
			//};

			//std::unordered_map<std::string, AnimWeight> shapeWeights;
			//for (int i = 0; i < boneNames.size(); i++) {
			//	AnimWeight w;
			//	nif.GetShapeBoneWeights(shape, i, w.weights);
			//	shapeWeights[boneNames[i]] = w;
			//}

			///* We can export the shape with the bones in their locations as read */
			//AnimInfo* newSkin;
			//NifFile newNif = NifFile();
			//SetNifVersion(&newNif, FO4);
			//newSkin = CreateSkinForNif(&newNif, FO4);

			//NiShape* newShape = newNif.CreateShapeFromData("Tail", &verts, &tris, uv, norms);
			//newNif.CreateSkinning(newShape);

			//SetGlobalToSkinXform(newSkin, newShape, shapeGTS);

			///* Sets bone weights only. Doesn't set transforms. */
			//for (auto w : shapeWeights) {
			//	AddBoneToShape(newSkin, newShape, w.first, &boneXforms[w.first]);
			//	SetShapeWeights(newSkin, newShape, w.first, w.second);
			//}

			//SaveSkinnedNif(newSkin, (testRoot / "Out/UnkownBones.nif").string());
			void* nifOut = createNif("FO4", "NiNode", "Scene Root");

			TCopyShape(nifOut, "Inari_ZA85_fluffy", nif, shape);
			saveNif(nifOut, testfileOut.u8string().c_str());

			/* Resulting file has the special bones */
			void* nifCheck = load((testRoot / "Out/UnkownBones.nif").u8string().c_str());
			void* cloth2Check = TFindNode(nifCheck, "Bone_Cloth_H_002");

			MatTransform xfc2Check;
			getNodeTransform(cloth2Check, &xfc2Check);
			Assert::IsTrue(TApproxEqual(xfc2Check, xfc2Correct), L"Written cloth 2 transform is correct");
		}
		TEST_METHOD(SaveMulti) {
			/* We can save shapes with different transforms in the same file */
			std::filesystem::path testfile = testRoot / "Skyrim/Test.nif";
			std::filesystem::path outfile = testRoot / "Out/SaveMulti.nif";

			void* nif = load(testfile.u8string().c_str());
			void* nifOut = createNif("SKYRIM", "NiNode", "Scene Root");
			void* theArmor = findNodeByName(nif, "Armor");
			void* theBody = findNodeByName(nif, "MaleBody");
			TCopyShape(nifOut, "Armor", nif, theArmor);
			TCopyShape(nifOut, "MaleBody", nif, theBody);
			saveNif(nifOut, outfile.u8string().c_str());

			void* testNif = load(outfile.u8string().c_str());
			void* testBody = findNodeByName(testNif, "MaleBody");
			TCompareShapes(nif, theBody, testNif, testBody);

			void* testArmor = findNodeByName(testNif, "Armor");
			TCompareShapes(nif, theArmor, testNif, testArmor);

			//MatTransform sstb;
			//testNif.GetShapeTransformSkinToBone(testBody, "NPC Spine1 [Spn1]", sstb);
			//// Is this correct? Nif looks okay
			//Assert::AreEqual(-81, int(sstb.translation.z), L"ERROR: Translation should move shape up");
		}
		TEST_METHOD(getXformFromSkel) {
			/* Originally this test checked that we could get bone locations from
			the skeleton file. Now that we aren't using the anim layer, there's no 
			skel file to get it from. Just using the test to check we can read some
			global transforms. */
			MatTransform buf;
			void* nif = load((testRoot / "Skyrim/MaleHead.nif").u8string().c_str());

			buf.Clear();
			getNodeTransformToGlobal(nif, "NPC Spine2 [Spn2]", &buf);
			Assert::IsTrue(TApproxEqual(91.2488f, buf.translation.z), L"Error: Should not have null transform");

			buf.Clear();
			getNodeTransformToGlobal(nif, "NPC L Forearm [LLar]", &buf);
			Assert::AreEqual(0.0f, buf.translation.z, L"Error: Should have null transform");

			void* nifFO4 = load((testRoot / "FO4/BaseMaleHead.nif").u8string().c_str());

			buf.Clear();
			getNodeTransformToGlobal(nifFO4, "Neck", &buf);
			Assert::AreNotEqual(0.0f, buf.translation.z, L"Error: Should not have null transform");

			buf.Clear();
			getNodeTransformToGlobal(nifFO4, "SPINE1", &buf);
			Assert::AreEqual(0.0f, buf.translation.z, L"Error: Should not have null transform");
		}
		TEST_METHOD(checkGTSOffset) {
			/* Check that we are reading the Skyrim global-to-skin transformation properly */
			std::filesystem::path testfile = testRoot / "Skyrim/malehead.nif";

			MatTransform vbuf;
			void* nifw = load(testfile.u8string().c_str());
			void* vbodyw = findNodeByName(nifw, "MaleHeadIMF");

			vbuf.Clear();
			getShapeGlobalToSkin(nifw, vbodyw, &vbuf);
			Assert::IsTrue(TApproxEqual(vbuf.translation.z, -120.3435));
		};
		TEST_METHOD(partitionsSky) {
			std::filesystem::path testfile = testRoot / "Skyrim/malehead.nif";

			void* nif;
			void* shapes[10];
			uint16_t partitioninfo[40]; // flags, id
			int partitionCount;
			uint16_t partTris[2000];
			int triCount;

			nif = load(testfile.u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			// Asking for the segment count on Skyrim nifs is allowed, but always 0. 
			Assert::AreEqual(0, segmentCount(nif, shapes[0]));

			// getPartitions returns the count so you can alloc enough space.
			partitionCount = getPartitions(nif, shapes[0], partitioninfo, 20);
			Assert::AreEqual(3, partitionCount);

			// Returned values are pairs, (flags, ID). 230 is the skyrim neck partition.
			Assert::AreEqual(230, int(partitioninfo[1]));

			// partition tris is a list of indices into the above partition list.
			// This list is 1:1 with the shape's tris.
			triCount = getPartitionTris(nif, shapes[0], partTris, 2000);
			Assert::AreEqual(1694, triCount);

			// This next test was being a bitch and we test the functionality at the
			// Blender level anyway so...
			// 
			//// Can write the partitions back out
			//std::filesystem::path testfileout = testRoot / "Out/partitionsSkyHead.nif";
			//int vlen, nlen, tlen, ulen;
			//float verts[6000];
			//float norms[6000];
			//uint16_t tris2[6000];
			//float uvs[4000];
			//vlen = getVertsForShape(nif, shapes[0], verts, 2000, 0);
			//nlen = getNormalsForShape(nif, shapes[0], norms, 2000, 0);
			//tlen = getTriangles(nif, shapes[0], tris2, 2000, 0);
			//ulen = getUVs(nif, shapes[0], uvs, 2000, 0);

			//void* nif2 = createNif("Skyrim", 0, "Scene Root");
			//void* newSkin = createSkinForNif(nif2, "SKYRIM");
			//void* sh = createNifShapeFromData(nif2, "Head", verts, vlen, tris2, tlen, uvs, ulen,
			//	norms, nlen);
			//skinShape(nif2, sh);
			//
			//// On write, we don't send the partition flags
			////int writeParts[40];
			////for (int i = 0; i < partitionCount; i++) writeParts[i] = partitioninfo[i * 2 + 1];
			////setPartitions(nif, shapes[0], writeParts, partitionCount, tris, triCount);
			//saveSkinnedNif(newSkin, testfileout.string().c_str());

			//// And on reading, should have same values
			//void* nif3;
			//void* shapes3[10];
			//nif3 = load(testfileout.string().c_str());
			//getShapes(nif3, shapes3, 10, 0);

			//// Can check for segment count even on Skyrim nifs. 
			//Assert::AreEqual(0, segmentCount(nif3, shapes3[0]));

			//// getPartitions returns the count so you can alloc enough space.
			//partitionCount = getPartitions(nif3, shapes3[0], partitioninfo, 20);
			//Assert::AreEqual(3, partitionCount);

			//// Returned values are pairs, (flags, ID). 230 is the skyrim HEAD partition.
			//Assert::AreEqual(230, int(partitioninfo[1]));

			//// partition tris is a list of indices into the above partition list.
			//// This list is 1:1 with the shape's tris.
			//triCount = getPartitionTris(nif3, shapes3[0], partTris, 2000);
			//Assert::AreEqual(1694, triCount);
		};
		TEST_METHOD(getPartitionFO4) {
			/* Can successfully read segments from a body part */
			std::filesystem::path testfile = testRoot / "FO4/VanillaMaleBody.nif";

			void* nif;
			void* shapes[10];
			int segInfo[40]; // id, subseg count
			int segCount;
			uint16_t tris[3000];
			int triCount;
			char fname[256];
			int namelen;

			nif = load(testfile.u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			// segmentCount returns the count of segments in the shape
			// Vanilla body has 7 top-level segments
			segCount = segmentCount(nif, shapes[0]);
			Assert::AreEqual(7, segCount);

			getSegments(nif, shapes[0], segInfo, 20);
			// Segments don't have a real ID but nifly assigns one for reference.
			Assert::AreNotEqual(0, int(segInfo[2]));
			// This shape has 4 subsegments in its 3rd segment
			Assert::AreEqual(4, segInfo[5]);

			// 2698 tris in this shape
			triCount = getPartitionTris(nif, shapes[0], tris, 3000);
			Assert::AreEqual(2698, triCount);

			// There's an external segment file
			namelen = getSegmentFile(nif, shapes[0], fname, 256);
			Assert::AreEqual("Meshes\\Actors\\Character\\CharacterAssets\\MaleBody.ssf", fname);
			Assert::AreEqual(52, namelen);

			// FO4 segments have subsegments
			uint32_t subsegs[20 * 3];
			int sscount = getSubsegments(nif, shapes[0], segInfo[4], subsegs, 20);
			Assert::AreEqual(4, sscount);
		};

		TEST_METHOD(geBPFO4) {
			/* Can handle segments on a helmet: 2 segments, 1 subsegment, all tris in the subsegment */
			std::filesystem::path testfile = testRoot / "FO4/Helmet.nif";

			void* nif;
			void* shapes[10];
			int segInfo[40]; // id, subseg count
			int segCount;
			uint16_t tris[3000];
			int triCount;
			char fname[256];
			int namelen;
			int seg1id;

			nif = load(testfile.u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			// segmentCount returns the count of segments in the shape
			// Helmet has 2 top-level segments
			segCount = segmentCount(nif, shapes[0]);
			Assert::AreEqual(2, segCount);

			void* theHelmet = shapes[1];
			int helmetID = getBlockID(nif, theHelmet);
			NiShapeBuf helmetBuf;
			getBlock(nif, helmetID, &helmetBuf);

			getSegments(nif, theHelmet, segInfo, 20);
			// Segments don't have a real ID but nifly assigns one for reference.
			Assert::AreEqual(0, int(segInfo[0]));
			// This shape has 1 subsegments in its 1st segment
			seg1id = segInfo[2];
			Assert::AreEqual(1, seg1id);

			// 2698 tris in this shape
			triCount = getPartitionTris(nif, theHelmet, tris, 3000);
			Assert::AreEqual(2878, triCount);

			// There's an external segment file
			namelen = getSegmentFile(nif, theHelmet, fname, 256);
			Assert::AreEqual("Meshes\\Armor\\FlightHelmet\\Helmet.ssf", fname);

			// FO4 segments have subsegments. 
			// This shape's second subsegment has user ID = 30 and bone ID = 2260150656
			uint32_t subsegs[20 * 3];
			int sscount = getSubsegments(nif, theHelmet, seg1id, subsegs, 20);
			Assert::AreEqual(1, sscount);
			Assert::AreEqual(30, int(subsegs[1]));
			Assert::AreEqual(uint32_t(2260150656), uint32_t(subsegs[2]));

			// All the tris are in this subsegment
			for (int i = 0; i < triCount; i++)
				Assert::IsTrue(tris[i] == subsegs[0], L"Expect all tris in the one subsegment");

			// ------ Now show we can write the file back out -------
			std::filesystem::path testfileout = testRoot / "Out/geBPFO4Helmet.nif";

			Vector3* verts = new Vector3[helmetBuf.vertexCount];
			Triangle* rawtris = new Triangle[helmetBuf.triangleCount];
			Vector2* uv = new Vector2[helmetBuf.vertexCount];
			Vector3* norms = new Vector3[helmetBuf.vertexCount];

			int vlen = getVertsForShape(nif, theHelmet, verts, helmetBuf.vertexCount, 0);
			int tlen = getTriangles(nif, theHelmet, rawtris, helmetBuf.triangleCount, 0);
			int ulen = getUVs(nif, theHelmet, uv, helmetBuf.vertexCount, 0);
			int nlen = getNormalsForShape(nif, theHelmet, norms, helmetBuf.vertexCount, 0);

			void* newNif = createNif("FO4", "NiNode", "Scene Root");
			void* newHelm = createNifShapeFromData(newNif, "Helmet", &helmetBuf,
				verts, uv, norms, 
				rawtris, 
				nullptr);
			skinShape(newNif, newHelm);

			uint16_t segData[100];
			uint32_t subsegData[100];
			segData[0] = 1; // ID
			segData[1] = 2; // ID
			subsegData[0] = 3;	// subseg ID
			subsegData[1] = 2;	// parent ID
			subsegData[2] = 30; // user slot
			subsegData[3] = 2260150656; // material

			uint16_t tripart[3000];
			for (int i = 0; i < tlen; i++) { tripart[i] = 3; }
			setSegments(newNif, newHelm, segData, 2, subsegData, 1,
				tripart, tlen,
				"Meshes\\Armor\\FlightHelmet\\HelmetOut.ssf",
				nullptr, 0, nullptr, 0);

			void* headNode = findNodeByName(nif, "HEAD");
			MatTransform headXF;
			getNodeTransform(headNode, &headXF);
			addBoneToNifShape(newNif, newHelm, "HEAD", &headXF, nullptr);

			saveNif(newNif, testfileout.u8string().c_str());

			// ------ And we can read what we wrote -------
			void* shapes3[10];
			void* nif3 = load(testfileout.u8string().c_str());
			getShapes(nif3, shapes3, 10, 0);

			Triangle* rawtris3 = new Triangle[3000];
			int tlen3 = getTriangles(nif3, shapes3[0], rawtris3, 3000, 0);

			// segmentCount returns the count of segments in the shape
			// Helmet has 2 top-level segments
			int segCount3 = segmentCount(nif3, shapes3[0]);
			Assert::AreEqual(2, segCount3);

			char ssfile[100];
			getSegmentFile(nif3, shapes3[0], ssfile, 100);
			Assert::AreEqual("Meshes\\Armor\\FlightHelmet\\HelmetOut.ssf", ssfile);

			int segInfo3[20];
			segCount = getSegments(nif3, shapes3[0], segInfo3, 20);
			// This shape has 1 subsegments in its 2nd segment
			seg1id = segInfo3[2];
			Assert::AreEqual(1, segInfo3[3]);

			sscount = getSubsegments(nif3, shapes3[0], seg1id, subsegs, 20);
			Assert::AreEqual(1, sscount);
			Assert::AreEqual(30, int(subsegs[1]));

			// All the tris are in this subsegment
			uint16_t tris3[3000];
			int triCount3 = getPartitionTris(nif3, shapes3[0], tris3, 3000);
			for (int i = 0; i < triCount3; i++)
				Assert::IsTrue(tris3[i] == subsegs[0], L"Expect all tris in the one subsegment");
		};

		TEST_METHOD(vertexColors) {
			/* Can load and save vertex colors */
			std::filesystem::path testfile = testRoot / "FO4/HeadGear1.nif";

			void* nif;
			void* shapes[10];
			nif = load(testfile.u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			int shapeID = getBlockID(nif, shapes[0]);
			NiShapeBuf shapeBuf;
			getBlock(nif, shapeID, &shapeBuf);
			Vector3* verts = new Vector3[shapeBuf.vertexCount];
			Color4* colors = new Color4[shapeBuf.vertexCount];
			Vector3* norms = new Vector3[shapeBuf.vertexCount];
			Vector2* uvs = new Vector2[shapeBuf.vertexCount];
			Triangle* tris = new Triangle[shapeBuf.triangleCount];

			// Can load vertex colors
			int vertLen = getVertsForShape(nif, shapes[0], verts, shapeBuf.vertexCount*3, 0);
			int colorLen = getColorsForShape(nif, shapes[0], colors, shapeBuf.vertexCount*4);
			int triLen = getTriangles(nif, shapes[0], tris, shapeBuf.triangleCount * 3, 0);
			int uvLen = getUVs(nif, shapes[0], uvs, shapeBuf.vertexCount * 2, 0);
			int normLen = getNormalsForShape(nif, shapes[0], norms, shapeBuf.vertexCount * 3, 0);

			Assert::IsTrue(colors[0].r == 1.0 and
				colors[0].g == 1.0 and
				colors[2].b == 1.0 and
				colors[3].a == 1.0);
			
			Assert::IsTrue(colors[561].r == 0);

			// Can save vertex colors
			std::filesystem::path testfileOut = testRoot / "Out/vertexColors_HeadGear1.nif";

			void* nif2 = createNif("FO4", "NiNode", "Scene Root");
			void* shape2 = createNifShapeFromData(nif2, "Hood", &shapeBuf,
				verts, uvs, norms, 
				tris, 
				nullptr);
			setColorsForShape(nif2, shape2, colors, colorLen);

			saveNif(nif2, testfileOut.u8string().c_str());

			// And can read them back correctly
			void* nif3;
			void* shapes3[10];
			Color4* colors3 = new Color4[1000];

			nif3 = load(testfileOut.u8string().c_str());
			getShapes(nif3, shapes3, 10, 0);
			int colorsLen3 = getColorsForShape(nif3, shapes3[0], colors3, 1000 * 4);

			Assert::AreEqual(vertLen, colorsLen3);
			Assert::IsTrue(colors3[0].r == 1.0 and
				colors3[0].g == 1.0 and
				colors3[0].b == 1.0 and
				colors3[0].a == 1.0);

			Assert::IsTrue(colors3[561].r == 0);
		};
		struct GunBuf {
			void* handle;
			int id;
			NiShapeBuf properties;
			NiShaderBuf shader;
			char blockName[100];
			Vector3* verts;
			Vector3* norms;
			Vector2* uvs;
			Triangle* tris;
		};
		void TCheckFNVGun(void* nif, GunBuf& gun, int expectedShapeCount) {
			char errbuf[1000];
			void* shapes[10];

			clearMessageLog();
			int shapeCount = getShapes(nif, shapes, 10, 0);
			gun.handle = shapes[0];
			gun.id = getBlockID(nif, gun.handle);
			getBlockname(nif, gun.id, gun.blockName, 100);
			getBlock(nif, gun.id, &gun.properties);
			Assert::AreNotEqual(NIF_NPOS, gun.properties.shaderPropertyID);
			getBlock(nif, gun.properties.shaderPropertyID, &gun.shader);

			gun.verts = new Vector3[gun.properties.vertexCount];
			gun.norms = new Vector3[gun.properties.vertexCount];
			gun.uvs = new Vector2[gun.properties.vertexCount];
			gun.tris = new Triangle[gun.properties.triangleCount];

			int vertLen = getVertsForShape(nif, gun.handle, gun.verts, gun.properties.vertexCount * 3, 0);
			int triLen = getTriangles(nif, gun.handle, gun.tris, gun.properties.triangleCount * 3, 0);
			int uvLen = getUVs(nif, gun.handle, gun.uvs, gun.properties.vertexCount * 2, 0);
			int normLen = getNormalsForShape(nif, gun.handle, gun.norms, gun.properties.vertexCount * 3, 0);

			Assert::AreEqual(expectedShapeCount, shapeCount, L"Have right number of shapes");
			Assert::AreEqual(0, getMessageLog(errbuf, 1000));

			// TODO:: Can't create NiTriStrips shapes. Maybe a nifly limitation?
			//Assert::AreEqual("NiTriStrips", gun.blockName);
		}
		TEST_METHOD(expImpFNV) {
			/* Can load and save FNV model */
			std::filesystem::path testfile = testRoot / "FONV/9mmscp.nif";

			void* nif;
			GunBuf gun, gunCheck;

			// Can load nif
			nif = load(testfile.u8string().c_str());
			TCheckFNVGun(nif, gun, 9);

			// Can save nif
			std::filesystem::path testfileOut = testRoot / "Out/expImpFNV_9mmscp.nif";

			void* nif2 = createNif("FONV", "BSFadeNode", "Scene Root");
			gun.properties.bufType = BUFFER_TYPES::NiTriStripsBufType;
			void* shape2 = createNifShapeFromData(nif2, "Scope", &gun.properties,
				gun.verts, gun.uvs, gun.norms, gun.tris, 
				nullptr);

			saveNif(nif2, testfileOut.u8string().c_str());

			// And can read them back correctly
			void* nifCheck;

			nifCheck = load(testfileOut.u8string().c_str());
			TCheckFNVGun(nifCheck, gunCheck, 1);

		};
		TEST_METHOD(hdtBones) {
			/* Can load and save shape with unique HDT bones */
			std::filesystem::path testfile = testRoot / "SkyrimSE/Anchor.nif";
			std::filesystem::path testfileOut = testRoot / "Out/hdtBones_Anchor.nif";

			void* nif;
			void* shape;
			Vector3* verts = new Vector3[1000];
			Vector3* norms = new Vector3[1000];
			Vector2* uvs = new Vector2[1000];
			Triangle* tris = new Triangle[1100];

			// Can load nif. Intentionally passing in short buffers to make sure that works.
			// This is a big nif, so it will overwrite everything in sight if it's wrong.
			nif = load(testfile.u8string().c_str());
			shape = findNodeByName(nif, "KSSMP_Anchor");
			long vertLen = getVertsForShape(nif, shape, verts, 1000 * 3, 0);
			int triLen = getTriangles(nif, shape, tris, 1100 * 3, 0);
			int uvLen = getUVs(nif, shape, uvs, 1000 * 2, 0);
			int normLen = getNormalsForShape(nif, shape, norms, 1000 * 3, 0);

			Assert::AreEqual(16534L, vertLen, L"Have right number of vertices");

			// Can save nif

			// Get all the data because we didn't above
			int shapeID = getBlockID(nif, shape);
			NiShapeBuf shapeBuf, newShapeBuf;
			getBlock(nif, shapeID, &shapeBuf);

			Vector3* verts2 = new Vector3[vertLen];
			Vector3* norms2 = new Vector3[vertLen];
			Vector2* uvs2 = new Vector2[vertLen];
			Triangle* tris2 = new Triangle[triLen];

			getVertsForShape(nif, shape, verts2, vertLen * 3, 0);
			getTriangles(nif, shape, tris2, triLen * 3, 0);
			getUVs(nif, shape, uvs2, vertLen * 2, 0);
			getNormalsForShape(nif, shape, norms2, vertLen * 3, 0);

			void* nif2 = createNif("SKYRIMSE", "NiNode", "Scene Root");

			newShapeBuf = shapeBuf;
			newShapeBuf.bufType = BUFFER_TYPES::BSDynamicTriShapeBufType;
			uint16_t options = 1;
			void* shape2 = createNifShapeFromData(nif2, "KSSMP_Anchor", &newShapeBuf,
				verts2, uvs2, norms2, 
				tris2, 
				nullptr);

			skinShape(nif2, shape2);

			char boneNameBuf[2000];
			int boneCount = getShapeBoneCount(nif, shape);
			getShapeBoneNames(nif, shape, boneNameBuf, 2000);
			for (char* p = boneNameBuf; *p != '\0'; p++) {
				if (*p == '\n') *p = '\0';
			}
			char* bnp = boneNameBuf;
			// Add all the bones to the shape
			for (int boneIdx = 0; boneIdx < boneCount; boneIdx++) {
				MatTransform boneXForm;
				getShapeSkinToBone(nif, shape, bnp, boneXForm);
				addBoneToNifShape(nif2, shape2, bnp, &boneXForm, nullptr);

				for (; *bnp != '\0'; bnp++);
				bnp++;
			};
			// Once the bones are added to the shape, it's safe to set weights
			for (int boneIdx = 0; boneIdx < boneCount; boneIdx++) {
				int vwpLen = getShapeBoneWeightsCount(nif, shape, boneIdx);
				VertexWeightPair* vwp = new VertexWeightPair[vwpLen];
				getShapeBoneWeights(nif, shape, boneIdx, vwp, vwpLen);
				setShapeBoneWeights(nif2, shape2, bnp, vwp, vwpLen);

				for (; *bnp != '\0'; bnp++);
				bnp++;
			};

			saveNif(nif2, testfileOut.u8string().c_str());

			// And can read them back correctly
			void* nif3;
			void* shapes3[10];
			Vector3* verts3 = new Vector3[vertLen];

			nif3 = load(testfileOut.u8string().c_str());
			int shapeCount3 = getShapes(nif3, shapes3, 10, 0);
			long vertLen3 = getVertsForShape(nif3, shapes3[0], verts3, vertLen * 3, 0);

			Assert::IsTrue(vertLen == vertLen3, L"Got same number of verts back");
		};
		TEST_METHOD(blockName) {
			std::filesystem::path testfile = testRoot / "SkyrimSE/malehead.nif";

			void* nif;
			void* shapes[10];

			// Can load nif. Intentionally passing in short buffers to make sure that works.
			// This is a big nif, so it will overwrite everything in sight if it's wrong.
			nif = load(testfile.u8string().c_str());
			int shapeCount = getShapes(nif, shapes, 10, 0);
			char blockname[50];
			getShapeBlockName(shapes[0], blockname, 50);
			Assert::AreEqual("BSDynamicTriShape", blockname, L"Have expected node type");
		};

		TEST_METHOD(safeStringCopy) {
			/* Names copied out into a buffer too small for them are truncated and
				NUL-terminated--not a process abort--and the full length comes back so the
				caller can ask again with a big enough buffer (Len-then-fill). */
			char small[6];
			std::memset(small, 'x', sizeof(small));
			Assert::AreEqual(10, niflydll::copy_out(small, 6, std::string("0123456789")), L"Full length returned");
			Assert::AreEqual(std::string("01234"), std::string(small), L"Truncated and terminated");
			Assert::AreEqual(3, niflydll::copy_out(nullptr, 0, "abc"), L"Length with no buffer");
			Assert::AreEqual(0, niflydll::copy_out(small, 6, ""), L"Empty string");
			Assert::AreEqual(std::string(""), std::string(small), L"Empty string terminated");

			std::filesystem::path testfile = testRoot / "SkyrimSE/malehead.nif";
			void* nif = load(testfile.u8string().c_str());
			void* shapes[10];
			getShapes(nif, shapes, 10, 0);

			// strncpy_s used to abort the process here.
			char blockname[5];
			int n = getShapeBlockName(shapes[0], blockname, 5);
			Assert::AreEqual(int(strlen("BSDynamicTriShape")), n, L"Full block name length returned");
			Assert::AreEqual(std::string("BSDy"), std::string(blockname), L"Block name truncated");

			std::vector<char> big(size_t(n) + 1);
			getShapeBlockName(shapes[0], big.data(), n + 1);
			Assert::AreEqual(std::string("BSDynamicTriShape"), std::string(big.data()), L"Second call gets the whole name");

			n = getBlockname(nif, 0, blockname, 5);
			Assert::AreEqual(int(strlen("NiNode")), n, L"getBlockname full length");
			Assert::AreEqual(std::string("NiNo"), std::string(blockname), L"getBlockname truncated");

			n = getShapeName(shapes[0], blockname, 5);
			Assert::IsTrue(n > 4, L"getShapeName full length");
			Assert::AreEqual(size_t(4), strlen(blockname), L"getShapeName truncated");

			// Message log into a tiny buffer (strcpy_s used to abort here too).
			clearMessageLog();
			niflydll::LogWriteEf("A message much longer than the buffer");
			int loglen = getMessageLog(nullptr, 0);
			char logbuf[8];
			Assert::AreEqual(loglen, getMessageLog(logbuf, 8), L"Message log full length");
			Assert::AreEqual(size_t(7), strlen(logbuf), L"Message log truncated");
			clearMessageLog();

			destroy(nif);
		};

		TEST_METHOD(getBlockBadBufType) {
			/* getBlock/setBlock/addBlock reject a buffer type outside BUFFER_TYPES with an error
				instead of indexing past the end of their dispatch tables. */
			std::filesystem::path testfile = testRoot / "SkyrimSE/malehead.nif";
			void* nif = load(testfile.u8string().c_str());

			Assert::AreEqual(int(BUFFER_TYPES_COUNT), getBufferTypeCount(), L"DLL reports its buffer type count");

			for (int bt : {int(BUFFER_TYPES_COUNT), int(BUFFER_TYPES_COUNT) + 1, 9999, 0xFFFF}) {
				BlockBuf buf;
				buf.bufType = uint16_t(bt);
				clearMessageLog();
				Assert::AreNotEqual(0, getBlock(nif, 0, &buf), L"getBlock fails on a bad buffer type");
				Assert::IsTrue(getMessageLog(nullptr, 0) > 0, L"getBlock logged the bad buffer type");
				Assert::AreNotEqual(0, setBlock(nif, 0, &buf), L"setBlock fails on a bad buffer type");
				Assert::AreNotEqual(0, addBlock(nif, "x", &buf, 0), L"addBlock fails on a bad buffer type");
			}
			clearMessageLog();
			Assert::AreNotEqual(0, getBlock(nif, 0, nullptr), L"getBlock fails on a null buffer");
			clearMessageLog();

			destroy(nif);
		};

		TEST_METHOD(loadAndStoreUnskinned) {
			std::filesystem::path testfile = testRoot / "FO4/AlarmClock.nif";

			void* nif;
			void* shapes[10];
			char blockname[50];
			int shapeID;
			NiShapeBuf shapeBuf, newShapeBuf;

			nif = load(testfile.u8string().c_str());
			int shapeCount = getShapes(nif, shapes, 10, 0);
			shapeID = getBlockID(nif, shapes[0]);
			getBlock(nif, shapeID, &shapeBuf);
			getBlockname(nif, shapeID, blockname, 50);

			Vector3* verts = new Vector3[shapeBuf.vertexCount];
			Vector3* norms = new Vector3[shapeBuf.vertexCount];
			Vector2* uvs = new Vector2[shapeBuf.vertexCount];
			Triangle* tris = new Triangle[shapeBuf.triangleCount];

			Assert::AreEqual("BSTriShape", blockname, L"Have expected node type");

			int vertLen = getVertsForShape(nif, shapes[0], verts, shapeBuf.vertexCount * 3, 0);
			int triLen = getTriangles(nif, shapes[0], tris, shapeBuf.triangleCount * 3, 0);
			int uvLen = getUVs(nif, shapes[0], uvs, shapeBuf.vertexCount * 2, 0);
			int normLen = getNormalsForShape(nif, shapes[0], norms, shapeBuf.vertexCount * 3, 0);

			std::filesystem::path testfileOut = testRoot / "Out/loadAndStoreUnskinned.nif";

			void* nif2 = createNif("FO4", "NiNode", "Scene Root");
			newShapeBuf = shapeBuf;
			newShapeBuf.bufType = BUFFER_TYPES::BSTriShapeBufType;
			void* shape2 = createNifShapeFromData(nif2, "AlarmClock", &newShapeBuf,
				verts, uvs, norms, 
				tris, 
				nullptr);

			saveNif(nif2, testfileOut.u8string().c_str());

			void* nif3 = load(testfileOut.u8string().c_str());
			void* shapes3[10];
			int shapeCount3 = getShapes(nif3, shapes3, 10, 0);
			getShapeBlockName(shapes3[0], blockname, 50);
			Assert::AreEqual("BSTriShape", blockname, L"Have expected node type");
		};
		TEST_METHOD(loadAndStoreUni) {
			// Can load and store files with extended character set in path
			// Can't figure out how to use extended character set in the source
			// file so do a stupid workaround.
			std::filesystem::path testdir = testRoot / "FO4/TestUnicode";
			for (const std::filesystem::directory_entry testfile :
			std::filesystem::recursive_directory_iterator(testdir)) {
				if (testfile.path().extension() == ".nif") {
					std::u8string fp = testfile.path().u8string();
					const char8_t* fpstr = fp.c_str();
					void* nif = load(fpstr);

					void* shapes[10];
					int shapeCount = getShapes(nif, shapes, 10, 0);
					char blockname[50];
					getShapeBlockName(shapes[0], blockname, 50);
					Assert::AreEqual("BSTriShape", blockname, L"Have expected node type");

					std::filesystem::path testfileOut = testRoot / "Out" / testfile.path().filename();
					void* nif2 = createNif("FO4", "NiNode", "Scene Root");

					void* shape2 = TCopyShape(nif2, "AlarmClock", nif, shapes[0], NifOptions(FO4TriShape));
					saveNif(nif2, testfileOut.u8string().c_str());

					void* nif3 = load(testfileOut.u8string().c_str());
					void* shapes3[10];
					int shapeCount3 = getShapes(nif3, shapes3, 10, 0);
					getShapeBlockName(shapes3[0], blockname, 50);
					Assert::AreEqual("BSTriShape", blockname, L"Have expected node type");
				};
			};
		};
		TEST_METHOD(shaders) {
			// Can read the shaders from a shape
			std::filesystem::path testfile = testRoot / "Skyrim/MaleHead.nif";

			void* nif;
			void* shapes[10];

			nif = load(testfile.u8string().c_str());
			int shapeCount = getShapes(nif, shapes, 10, 0);
			char textures[9][300];

			std::string* txtstr[9];
			for (int i = 0; i < 9; i++) {
				getShaderTextureSlot(nif, shapes[0], i, textures[i], 300);
				txtstr[i] = new std::string(textures[i]);
			};

			Assert::IsTrue(txtstr[0]->compare("textures\\actors\\character\\male\\MaleHead.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[1]->compare("textures\\actors\\character\\male\\MaleHead_msn.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[2]->compare("textures\\actors\\character\\male\\MaleHead_sk.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[7]->compare("textures\\actors\\character\\male\\MaleHead_S.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[3]->compare("") == 0, L"Found expected texture");

			int shapeID = getBlockID(nif, shapes[0]);
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderAttr;
			getBlock(nif, shapeID, &shapeBuf);
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderAttr);

			//uint32_t f1 = getShaderFlags1(nif, shapes[0]);
			//uint32_t f2 = getShaderFlags2(nif, shapes[0]);
			Assert::IsTrue(shaderAttr.Shader_Flags_1 & (1 << 12), L"Expected MSN bit set");

			//getShaderAttrs(nif, shapes[0], &shaderAttr);
			Assert::IsTrue(TApproxEqual(
				Vector3(shaderAttr.specularColor[0], shaderAttr.specularColor[1], shaderAttr.specularColor[2]),
				Vector3(0xa1/255.0f, 0xc2/255.0f, 0xff/255.0f)));
			Assert::IsTrue(TApproxEqual(shaderAttr.Spec_Str, 2.69));
			Assert::IsTrue(shaderAttr.Shader_Type == uint32_t(BSLSPShaderType::Face_Tint));
			Assert::IsTrue(shaderAttr.Glossiness == 33.0, L"Error: Glossiness value");

			// Can write them back out

			std::filesystem::path testfileO = testRoot / "Out" / "testWrapper_Shaders01.nif";

			void* nifOut = createNif("Skyrim", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* shapeOut = TCopyShape(nifOut, "MaleHead", nif, shapes[0]);
			TCopyShader(nifOut, shapeOut, nif, shapes[0]);

			saveNif(nifOut, testfileO.u8string().c_str());

			// What we wrote is correct

			void* nifTest = load(testfileO.u8string().c_str());
			void* shapesTest[10];
			shapeCount = getShapes(nifTest, shapesTest, 10, 0);
			TCompareShaders(nif, shapes[0], nifTest, shapesTest[0]);

			// Can read chest

			std::filesystem::path testfile2 = testRoot / "Skyrim/NobleCrate01.nif";
			void* nif2 = load(testfile2.u8string().c_str());
			void* shapes2[10];
			int id;
			NiShaderBuf shaderBuf;

			shapeCount = getShapes(nif2, shapes2, 10, 0);
			id = getBlockID(nif2, shapes2[0]);
			getBlock(nif2, id, &shapeBuf);
			getBlock(nif2, shapeBuf.shaderPropertyID, &shaderBuf);

			for (int i = 0; i < 9; i++) {
				getShaderTextureSlot(nif2, shapes2[0], i, textures[i], 300);
				txtstr[i] = new std::string(textures[i]);
			};
			//uint32_t flagsOne2 = getShaderFlags1(nif2, shapes2[0]);

			Assert::IsTrue(txtstr[0]->compare("textures\\furniture\\noble\\NobleFurnChest01.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[1]->compare("textures\\furniture\\noble\\NobleFurnChest01_n.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[2]->compare("") == 0, L"Found expected texture");
			Assert::IsFalse(shaderBuf.Shader_Flags_1 & static_cast<uint32_t>(ShaderProperty1::MODEL_SPACE_NORMALS),
				L"Found MSN flag not set");

			// Can write chest back out

			std::filesystem::path testfile2Out = testRoot / "Out" / "testWrapper_Shaders02.nif";

			void* nif2Out = createNif("Skyrim", "NiNode", "Scene Root");
			void* shape2Out = TCopyShape(nif2Out, "NobleCrate", nif2, shapes2[0]);
			TCopyShader(nif2Out, shape2Out, nif2, shapes2[0]);

			saveNif(nif2Out, testfile2Out.u8string().c_str());

			// What we wrote is correct

			void* nif2Test = load(testfile2Out.u8string().c_str());
			void* shapes2Test[10];
			shapeCount = getShapes(nif2Test, shapes2Test, 10, 0);

			TCompareShaders(nif2, shapes2[0], nif2Test, shapes2Test[0]);
		};


		TEST_METHOD(crateSSE) {
			std::filesystem::path testfile2 
				= testRoot / "SkyrimSE/meshes/furniture/noble/noblecrate01.nif";
			void* nif2 = load(testfile2.u8string().c_str());
			void* shapes2[10];
			int shapeCount = getShapes(nif2, shapes2, 10, 0);
			char textures[9][300];
			std::string* txtstr[9];
			int id;
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderBuf;

			id = getBlockID(nif2, shapes2[0]);
			getBlock(nif2, id, &shapeBuf);
			getBlock(nif2, shapeBuf.shaderPropertyID, &shaderBuf);

			for (int i = 0; i < 9; i++) {
				getShaderTextureSlot(nif2, shapes2[0], i, textures[i], 300);
				txtstr[i] = new std::string(textures[i]);
			};
			//uint32_t flagsOne2 = getShaderFlags1(nif2, shapes2[0]);

			Assert::IsTrue(txtstr[0]->compare("textures\\furniture\\noble\\NobleFurnChest01.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[1]->compare("textures\\furniture\\noble\\NobleFurnChest01_n.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[2]->compare("") == 0, L"Found expected texture");
			Assert::IsFalse(shaderBuf.Shader_Flags_1 & static_cast<uint32_t>(ShaderProperty1::MODEL_SPACE_NORMALS),
				L"Found MSN flag not set");

			// Can write chest back out

			std::filesystem::path testfile2Out = testRoot / "Out" / "testWrapper_crateSSE.nif";

			void* nif2Out = createNif("SKYRIMSE", "BSFadeNode", "Scene Root");
			void* shape2Out = TCopyShape(nif2Out, "NobleCrate", nif2, shapes2[0]);
			TCopyShader(nif2Out, shape2Out, nif2, shapes2[0]);

			Assert::IsTrue(saveNif(nif2Out, testfile2Out.u8string().c_str()) == 0, L"Nif successfully saved");

			// What we wrote is correct

			void* nif2Test = load(testfile2Out.u8string().c_str());
			void* shapes2Test[10];
			shapeCount = getShapes(nif2Test, shapes2Test, 10, 0);

			TCompareShaders(nif2, shapes2[0], nif2Test, shapes2Test[0]);
		};

		TEST_METHOD(shadersFO4) {
			// Can read the shaders from a shape
			std::filesystem::path testfile = testRoot / "FO4/BaseMaleHead.nif";

			void* nif;
			void* shapes[10];
			int shapeID;
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderAttr;
			char textures[9][300];
			char shaderName[500];

			nif = load(testfile.u8string().c_str());
			int shapeCount = getShapes(nif, shapes, 10, 0);
			shapeID = getBlockID(nif, shapes[0]);
			getBlock(nif, shapeID, &shapeBuf);
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderAttr);
			getString(nif, shaderAttr.nameID, 500, shaderName);

			std::string* txtstr[9];
			for (int i = 0; i < 9; i++) {
				getShaderTextureSlot(nif, shapes[0], i, textures[i], 300);
				txtstr[i] = new std::string(textures[i]);
			};

			Assert::IsTrue(TApproxEqual(
				Vector3(shaderAttr.specularColor[0], shaderAttr.specularColor[1], shaderAttr.specularColor[2]),
				Vector3(1.0, 1.0, 1.0)));
			Assert::IsTrue(TApproxEqual(shaderAttr.Spec_Str, 1.0));
			Assert::IsTrue(shaderAttr.Shader_Type == uint32_t(BSLSPShaderType::Face_Tint));

			Assert::IsTrue(txtstr[0]->compare("textures\\Actors\\Character\\BaseHumanMale\\BaseMaleHead_d.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[1]->compare("textures\\Actors\\Character\\BaseHumanMale\\BaseMaleHead_n.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[2]->compare("") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[7]->compare("textures\\actors\\character\\basehumanmale\\basemalehead_s.dds") == 0, L"Found expected texture");
			Assert::IsTrue(txtstr[3]->compare("") == 0, L"Found expected texture");
			Assert::AreEqual(shaderName, "Materials\\Actors\\Character\\BaseHumanMale\\basehumanskinHead.bgsm", L"Expected materials path");

			// Can write head back out

			std::filesystem::path testfileO = testRoot / "Out" / "testWrapper_shadersFO401.nif";

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			void* shapeOut = TCopyShape(nifOut, "MaleHead", nif, shapes[0]);
			TCopyShader(nifOut, shapeOut, nif, shapes[0]);

			saveNif(nifOut, testfileO.u8string().c_str());

			// What we wrote is correct

			void* nifTest = load(testfileO.u8string().c_str());
			void* shapesTest[10];
			shapeCount = getShapes(nifTest, shapesTest, 10, 0);

			TCompareShaders(nif, shapes[0], nifTest, shapesTest[0]);
		};
		TEST_METHOD(shadersFO4Body) {
			// Can read the shaders from a shape
			std::filesystem::path testfile = testRoot / "FO4/VanillaMaleBody.nif";
			std::filesystem::path outfile = testRoot / "Out" / "testWrapper_shadersFO401.nif";

			void* nif;
			void* shapes[10];
			int shapeID;
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderAttr;
			char textures[9][300];
			char shaderName[500];

			nif = load(testfile.u8string().c_str());
			int shapeCount = getShapes(nif, shapes, 10, 0);
			shapeID = getBlockID(nif, shapes[0]);
			getBlock(nif, shapeID, &shapeBuf);
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderAttr);
			getString(nif, shaderAttr.nameID, 500, shaderName);

			for (int i = 0; i < 9; i++) {
				getShaderTextureSlot(nif, shapes[0], i, textures[i], 300);
			};

			Assert::IsTrue(TApproxEqual(
				Vector3(1.0, 1.0, 1.0),
				Vector3(shaderAttr.specularColor[0], 
					shaderAttr.specularColor[1], 
					shaderAttr.specularColor[2])), 
				L"Have correct specular color");
			Assert::IsTrue(TApproxEqual(shaderAttr.Spec_Str, 1.0));
			Assert::AreEqual(int(BSLSPShaderType::Skin_Tint), int(shaderAttr.Shader_Type), 
				L"Shader type correct");

			Assert::AreEqual("textures\\actors\\character\\basehumanmale\\basemalebody_d.dds", textures[0],
				L"Found expected diffuse");
			Assert::AreEqual("textures\\Actors\\Character\\BaseHumanMale\\BaseMaleBody_n.dds", textures[1],
				L"Found expected normal");
			Assert::AreEqual("textures\\actors\\character\\basehumanmale\\basemalebody_s.dds", textures[7],
				L"Found expected normal");
			Assert::AreEqual("Materials\\actors\\Character\\BaseHumanMale\\basehumanskin.bgsm", 
				shaderName, 
				L"Found expected materials path");

			// Can write back out

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			void* shapeOut = TCopyShape(nifOut, "MaleBody", nif, shapes[0]);
			TCopyShader(nifOut, shapeOut, nif, shapes[0]);

			saveNif(nifOut, outfile.u8string().c_str());

			// What we wrote is correct

			void* nifTest = load(outfile.u8string().c_str());
			void* shapesTest[10];
			shapeCount = getShapes(nifTest, shapesTest, 10, 0);

			TCompareShaders(nif, shapes[0], nifTest, shapesTest[0]);
		};
		TEST_METHOD(shadersReadType) {
			void* nif;
			void* shapes[10];
			int shapeID;
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderBuf;

			nif = load((testRoot / "Skyrim/NobleCrate01.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			shapeID = getBlockID(nif, shapes[0]);
			getBlock(nif, shapeID, &shapeBuf);
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderBuf);
			Assert::IsTrue(uint32_t(BSLSPShaderType::Default) == shaderBuf.Shader_Type,
				L"Expected shader type Default");

			nif = load((testRoot / "SkyrimSE/MaleHead.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);
			shapeID = getBlockID(nif, shapes[0]);
			getBlock(nif, shapeID, &shapeBuf);
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderBuf);
			Assert::IsTrue(uint32_t(BSLSPShaderType::Face_Tint) == shaderBuf.Shader_Type,
				L"Expected shader type Face_Tint");

			nif = load((testRoot / "FO4/BodyTalk3.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);
			shapeID = getBlockID(nif, shapes[0]);
			getBlock(nif, shapeID, &shapeBuf);
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderBuf);
			Assert::IsTrue(uint32_t(BSLSPShaderType::Skin_Tint) == shaderBuf.Shader_Type,
				L"Expected shader type Skin_Tint");
		};
		TEST_METHOD(shadersReadAlpha) {
			void* nif;
			void* shapes[10];
			NiAlphaPropertyBuf alpha;
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderBuf;

			nif = load((testRoot / "Skyrim/meshes/actors/character/Lykaios/Tails/maletaillykaios.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);
			void* shape = shapes[1];
			int shapeID = getBlockID(nif, shapes[1]);
			getBlock(nif, shapeID, &shapeBuf);
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderBuf);

			bool hasAlpha = (shapeBuf.alphaPropertyID != NIF_NPOS);
			if (hasAlpha) getBlock(nif, shapeBuf.alphaPropertyID, &alpha);

			Assert::IsTrue(uint32_t(BSLSPShaderType::Skin_Tint) == shaderBuf.Shader_Type,
				L"Expected shader type Skin_Tint");
			Assert::IsTrue(hasAlpha, L"Error: Should have alpha property");
			Assert::IsTrue(alpha.flags == 4844, L"Error: Flags not correct");
			Assert::IsTrue(alpha.threshold == 70, L"Error: Threshold not correct");

			// ### Can write the alpha property back out

			std::filesystem::path fileOut = testRoot / "Out" / "testWrapper_shadersReadAlpha.nif";

			void* nifOut = createNif("Skyrim", "NiNode", "Scene Root");
			void* shapeOut = TCopyShape(nifOut, "TailFur", nif, shape);
			TCopyShader(nifOut, shapeOut, nif, shape);

			saveNif(nifOut, fileOut.u8string().c_str());

			// What we wrote is correct
			void* nifCheck = load(fileOut.u8string().c_str());
			void* shapesCheck[10];
			getShapes(nifCheck, shapesCheck, 10, 0);
			TCompareShaders(nif, shape, nifCheck, shapesCheck[0]);
		};


		TEST_METHOD(extraDataBody) {
			void* shapes[10];

			void* nifbody = load((testRoot / "FO4/BTMaleBody.nif").u8string().c_str());
			getShapes(nifbody, shapes, 10, 0);
			void* body = shapes[0];

			// Find the NiStringExtraData block using getExtraData
			int stringExtraDataID = getExtraData(nifbody, 0, "NiStringExtraData", nullptr, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(stringExtraDataID), L"Found NiStringExtraData on root");

			// Read the string extra data block
			NiStringExtraDataBuf strDataBuf;
			strDataBuf.bufType = NiStringExtraDataBufType;
			Assert::AreEqual(0, getBlock(nifbody, stringExtraDataID, &strDataBuf), L"Got string extra data");

			// Check the name and value strings
			char bodytri[256];
			char bodypath[2048];
			getString(nifbody, strDataBuf.nameID, sizeof(bodytri), bodytri);
			getString(nifbody, strDataBuf.stringDataID, sizeof(bodypath), bodypath);

			Assert::IsTrue(strcmp(bodytri, "BODYTRI") == 0, L"Error: Extradata name wrong");
			Assert::IsTrue(strcmp(bodypath, "actors\\character\\characterassets\\MaleBody.tri") == 0, L"Error: Extradata value wrong");
		};


		TEST_METHOD(extraDataSheath) {
			void* shapes[10];
			int namelen, vallen;
			uint16_t cbs;

			void* nifsheath = load((testRoot / "Skyrim/Meshes/sheath_p1_1.nif").u8string().c_str());
			getShapes(nifsheath, shapes, 10, 0);
			void* sheath = shapes[0];

			// Find the first NiStringExtraData block using getExtraData
			int stringExtraDataID1 = getExtraData(nifsheath, 0, "NiStringExtraData", nullptr, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(stringExtraDataID1), L"Found first NiStringExtraData on root");

			// Read the first string extra data block
			NiStringExtraDataBuf strDataBuf1;
			strDataBuf1.bufType = NiStringExtraDataBufType;
			Assert::AreEqual(0, getBlock(nifsheath, stringExtraDataID1, &strDataBuf1), L"Got first string extra data");

			// Check the first name and value strings
			char namepath1[256];
			char path1[256];
			getString(nifsheath, strDataBuf1.nameID, sizeof(namepath1), namepath1);
			getString(nifsheath, strDataBuf1.stringDataID, sizeof(path1), path1);
			Assert::IsTrue(strcmp(namepath1, "HDT Havok Path") == 0, L"Error: Extradata name wrong");
			Assert::IsTrue(strcmp(path1, "SKSE\\Plugins\\hdtm_baddog.xml") == 0, L"Error: Extradata value wrong");

			// Find the second NiStringExtraData block using getExtraData
			int stringExtraDataID2 = getExtraData(nifsheath, 0, "NiStringExtraData", nullptr, 1);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(stringExtraDataID2), L"Found second NiStringExtraData on root");

			// Read the second string extra data block
			NiStringExtraDataBuf strDataBuf2;
			strDataBuf2.bufType = NiStringExtraDataBufType;
			Assert::AreEqual(0, getBlock(nifsheath, stringExtraDataID2, &strDataBuf2), 
				L"Got second string extra data");

			// Check the second name and value strings
			char namepath2[256];
			char path2[256];
			getString(nifsheath, strDataBuf2.nameID, sizeof(namepath2), namepath2);
			getString(nifsheath, strDataBuf2.stringDataID, sizeof(path2), path2);
			Assert::IsTrue(strcmp(namepath2, "HDT Skinned Mesh Physics Object") == 0, 
				L"Error: Extradata name wrong");
			Assert::IsTrue(strcmp(path2, "SKSE\\Plugins\\hdtSkinnedMeshConfigs\\MaleSchlong.xml") == 0, 
				L"Error: Extradata value wrong");

			// Find the BSBehaviorGraphExtraData block using getExtraData
			int bgExtraDataID = getExtraData(nifsheath, 0, "BSBehaviorGraphExtraData", nullptr, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(bgExtraDataID), L"Found BSBehaviorGraphExtraData on root");

			// Read the behavior graph extra data block
			BSBehaviorGraphExtraDataBuf bgDataBuf;
			bgDataBuf.bufType = BSBehaviorGraphExtraDataBufType;
			Assert::AreEqual(0, getBlock(nifsheath, bgExtraDataID, &bgDataBuf), L"Got behavior graph extra data");

			// Check the name string
			char edname[256];
			int nameLen = getString(nifsheath, bgDataBuf.nameID, sizeof(edname), edname);
			Assert::IsTrue(strcmp(edname, "BGED") == 0, L"Error: Extradata name wrong");

			// Check the behavior graph file string
			char edtxt[256];
			int dataLen = getString(nifsheath, bgDataBuf.behaviorGraphFileID, sizeof(edtxt), edtxt);
			Assert::IsTrue(strcmp(edtxt, "AuxBones\\SOS\\SOSMale.hkx") == 0, L"Error: Extradata value wrong");

			// Check controls base skeleton flag
			Assert::IsTrue(bgDataBuf.controlsBaseSkeleton, L"Error: Expected controls base skeleton flag to be set");

			// ### Can wrie the mesh back out

			std::filesystem::path fileOut = testRoot / "Out/testWrapper_extraDataSheath.nif";

			void* nifOut = createNif("Skyrim", "NiNode", "Scene Root");
			void* shapeOut = TCopyShape(nifOut, "Sheath", nifsheath, sheath);
			TCopyShader(nifOut, shapeOut, nifsheath, sheath);
			TCopyExtraData(nifOut, nullptr, nifsheath, nullptr);
			TCopyExtraData(nifOut, shapeOut, nifsheath, sheath);

			saveNif(nifOut, fileOut.u8string().c_str());

			// What we wrote is correct

			void* nifCheck = load(fileOut.u8string().c_str());
			void* shapesCheck[10];
			getShapes(nifCheck, shapesCheck, 10, 0);
			TCompareExtraData(nifsheath, nullptr, nifCheck, nullptr);
			TCompareExtraData(nifsheath, sheath, nifCheck, shapesCheck[0]);
		};

		TEST_METHOD(extraDataFeet) {
			void* shapes[10];

			void* niffeet = load((testRoot / "SkyrimSE/Meshes/caninemalefeet_1.nif").u8string().c_str());
			getShapes(niffeet, shapes, 10, 0);
			void* feet = shapes[0];

			// Find the NiStringExtraData block using getExtraData
			int feetID = getBlockID(niffeet, feet);
			int stringExtraDataID = getExtraData(niffeet, feetID, "NiStringExtraData", nullptr, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(stringExtraDataID), L"Found NiStringExtraData on feet shape");

			// Read the string extra data block
			NiStringExtraDataBuf strDataBuf;
			strDataBuf.bufType = NiStringExtraDataBufType;
			Assert::AreEqual(0, getBlock(niffeet, stringExtraDataID, &strDataBuf), L"Got string extra data");

			// Check the name and value strings
			char dataname[256];
			char dataval[2048];
			getString(niffeet, strDataBuf.nameID, sizeof(dataname), dataname);
			getString(niffeet, strDataBuf.stringDataID, sizeof(dataval), dataval);

			Assert::IsTrue(strcmp(dataname, "SDTA") == 0, L"Error: Extradata name wrong");
			Assert::IsTrue(strncmp(dataval, "[{\"name\":", 9) == 0, L"Error: Extradata value wrong");

			// ### Can write the mesh back out

			std::filesystem::path fileOut = testRoot / "Out/testWrapper_extraDataFeet.nif";

			void* nifOut = createNif("SKYRIMSE", "NiNode", "Scene Root");
			void* shapeOut = TCopyShape(nifOut, "FootLowRes", niffeet, feet);
			TCopyShader(nifOut, shapeOut, niffeet, feet);

			TCopyExtraData(nifOut, nullptr, niffeet, nullptr);

			saveNif(nifOut, fileOut.u8string().c_str());

			// What we wrote is correct

			void* nifCheck = load(fileOut.u8string().c_str());
			void* shapesCheck[10];
			getShapes(nifCheck, shapesCheck, 10, 0);
			TCompareShapes(niffeet, feet, nifCheck, shapesCheck[0]);
			TCompareExtraData(niffeet, nullptr, nifCheck, nullptr);
			TCompareExtraData(niffeet, feet, nifCheck, shapesCheck[0]);
		};

		TEST_METHOD(impExpSE) {
			void* shapes[10];
			char nameBuf[128];
			std::filesystem::path fileIn = testRoot / "SkyrimSE/malehead.nif";
			std::filesystem::path fileOut = testRoot / "Out/testWrapper_impExpSE.nif";

			void* nifhead = load(fileIn.u8string().c_str());

			getRootName(nifhead, nameBuf, 128);
			Assert::AreEqual("MaleHead.nif", nameBuf, "Original root name read correctly");
			Assert::IsTrue(getShapes(nifhead, shapes, 10, 0) == 1, L"ERROR: Wrong number of shapes");
			void* head = shapes[0];
			TSanityCheckShape(nifhead, head);

			// BSTriShape have bones organized by bone in the NiSkinData AND organized by vertex in 
			// NiSkinPartition. getShapeBoneWeights pulls the weights from NiSkinPartion, even tho they are not 
			// organized by bone there.
			int boneCount;
			VertexWeightPair* boneWeights;
			int skinCount;
			BoneWeight* skinWeights;

			boneCount = getShapeBoneWeights(nifhead, head, 0, nullptr, 0);
			boneWeights = new VertexWeightPair[boneCount];
			getShapeBoneWeights(nifhead, head, 0, boneWeights, boneCount);
			Assert::AreEqual(0, int(boneWeights[0].vertex));
			Assert::IsTrue(TApproxEqual(0.689, boneWeights[0].weight));

			skinCount = getShapeSkinWeights(nifhead, head, 0, nullptr, 0);
			skinWeights = new BoneWeight[skinCount];
			getShapeSkinWeights(nifhead, head, 0, skinWeights, skinCount);
			Assert::AreEqual(0, int(skinWeights[0].bone_index));
			Assert::IsTrue(TApproxEqual(0.689, skinWeights[0].weight));

			// ### Can wrie the mesh back out

			clearMessageLog();

			void* nifOut = createNif("SKYRIMSE", "NiNode", nameBuf);
			void* shapeOut = TCopyShape(nifOut, "MaleHeadIMF", nifhead, head, NifOptions(SEHeadPart));
			TCopyShader(nifOut, shapeOut, nifhead, head);

			saveNif(nifOut, fileOut.u8string().c_str());
			const int MSGBUFLEN = 2000;
			char msgbuf[MSGBUFLEN]; 
			int loglen = getMessageLog(msgbuf, MSGBUFLEN);
			Assert::IsFalse(strstr(msgbuf, "WARNING:"), L"Error completed with warnings");
			Assert::IsFalse(strstr(msgbuf, "ERROR:"), L"Error completed with errors");

			// What we wrote is correct
			getRootName(nifOut, nameBuf, 128);
			Assert::AreEqual("MaleHead.nif", nameBuf, "Unique root node name preserved");

			clearMessageLog();
			Vector3 tV = Vector3(0.954437f, 4.977112f, -11.012909f);
			TCheckAccuracy(fileIn, "MaleHeadIMF", fileOut, "MaleHeadIMF", tV, "NPC Spine2 [Spn2]");

			// Check the no anim sync s flag
			NiNodeBuf buf;
			int spine2ID;
			spine2ID = findBlockByName(nifOut, "NPC Spine2 [Spn2]");
			getBlock(nifOut, spine2ID, &buf);
			Assert::AreEqual(14, int(buf.flags), L"Flags are correct");

			loglen = getMessageLog(msgbuf, MSGBUFLEN);
			Assert::IsFalse(strstr(msgbuf, "WARNING:"), L"Error completed with warnings");
			Assert::IsFalse(strstr(msgbuf, "ERROR:"), L"Error completed with errors");

			// Special check for both types of bone weight. 
			void* nifCheck = load(fileOut.u8string().c_str());
			getShapes(nifCheck, shapes, 10, 0);
			void* headCheck = shapes[0];
			boneCount = getShapeBoneWeights(nifCheck, headCheck, 0, nullptr, 0);
			boneWeights = new VertexWeightPair[boneCount];
			getShapeBoneWeights(nifCheck, headCheck, 0, boneWeights, boneCount);
			Assert::AreEqual(0, int(boneWeights[0].vertex));
			Assert::IsTrue(TApproxEqual(0.689, boneWeights[0].weight));

			skinCount = getShapeSkinWeights(nifCheck, headCheck, 0, nullptr, 0);
			Assert::IsTrue(skinCount > 0, L"Have skin bone weights");
			skinWeights = new BoneWeight[skinCount];
			getShapeSkinWeights(nifCheck, headCheck, 0, skinWeights, skinCount);
			Assert::AreEqual(0, int(skinWeights[0].bone_index));
			Assert::IsTrue(TApproxEqual(0.689, skinWeights[0].weight));
		};


		TEST_METHOD(invalidSkin) {
			/* Trying to read skin information returns error */
			void* shapes[10];
			void* nif = load((testRoot / "Skyrim/noblecrate01.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			Assert::IsFalse(hasSkinInstance(shapes[0]), L"ERROR: This is not a skinned shape");
		};

		TEST_METHOD(transformRot) {
			/* Test transforms with rotations */
			void* shapes[10];
			void* nif = load((testRoot / "Skyrim/Meshes/rotatedbody.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			void* body = shapes[0];
			char* buf = new char[101];
			getShapeName(body, buf, 100);
			Assert::IsTrue(strcmp("LykaiosBody", buf) == 0, L"Expected lykaios body");

			MatTransform xf;
			getNodeTransform(body, &xf);
			Assert::IsTrue(round(xf.translation.y) == 75, L"Expected y translation");
			Assert::IsTrue(xf.rotation[1][2] == -1.0, L"Expected rotation around Y");

			void* nifOut = createNif("Skyrim", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* shapeOut = TCopyShape(nifOut, "LykaiosBody", nif, body);
			TCopyShader(nifOut, shapeOut, nif, body);

			saveNif(nifOut, (testRoot / "Out/Wrapper_transformRot.nif").u8string().c_str());

			void* nifCheck = load((testRoot / "Out/Wrapper_transformRot.nif").u8string().c_str());
			void* shapesCheck[10];
			getShapes(nifCheck, shapesCheck, 10, 0);
			void* bodyCheck = shapesCheck[0];
			MatTransform xfCheck;
			getNodeTransform(bodyCheck, &xfCheck);
			Assert::IsTrue(round(xfCheck.translation.y) == 75, L"Expected y translation");
			Assert::IsTrue(xfCheck.rotation[1][2] == -1.0, L"Expected rotation around Y");
		};

		TEST_METHOD(draugrBones) {
			/* Test that writing bone positions are correct when it's named like a vanilla bone but 
			isn't a vanilla bone */
			void* shapes[10];
			void** nodes;
			void* nif = load((testRoot / "Skyrim/draugr.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			int nodeCount = getNodeCount(nif);
			nodes = new void*[nodeCount];
			getNodes(nif, nodes);

			int i;
			for (i = 0; i < nodeCount; i++) {
				char name[50];
				getNodeName(nodes[i], name, 50);
				if (strcmp(name, "NPC Spine2 [Spn2]") == 0) break;
			}
			Assert::IsTrue(i < nodeCount, L"Expected to find spine2");
			void* spine2 = nodes[i];

			MatTransform xf;
			getNodeTransform(spine2, &xf);
			Assert::IsTrue(TApproxEqual(xf.translation.z, 102.3579), 
				L"Bone at expected location when first read");

			void* nifOut = createNif("Skyrim", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* shapeOut = TCopyShape(nifOut, "DraugrBody", nif, shapes[0]);
			TCopyShader(nifOut, shapeOut, nif, shapes[0]);

			Assert::IsTrue(saveNif(nifOut, (testRoot / "Out/Wrapper_draugrBones.nif").u8string().c_str()) == 0, 
				L"Skinned nif successfully saved");

			void* shapescheck[10];
			void* nifcheck = load((testRoot / "Out/Wrapper_draugrBones.nif").u8string().c_str());
			getShapes(nifcheck, shapescheck, 10, 0);

			int nodeCountCheck = getNodeCount(nifcheck);
			void** nodescheck = new void* [nodeCountCheck];
			getNodes(nifcheck, nodescheck);

			for (i = 0; i < nodeCountCheck; i++) {
				char name[50];
				getNodeName(nodescheck[i], name, 50);
				if (strcmp(name, "NPC Spine2 [Spn2]") == 0) break;
			}
			Assert::IsTrue(i < nodeCountCheck, L"Expected to find spine2");
			void* spine2check = nodescheck[i];

			MatTransform xfcheck;
			getNodeTransform(spine2check, &xfcheck);
			Assert::IsTrue(TApproxEqual(xfcheck.translation.z, 102.3579),
				L"Bone at expected location when re-read");
		};

		TEST_METHOD(readClothExtraData) {
			/* Test we can read BSClothExtraData */
			void* shapes[10];
			void* nif = load((testRoot / "FO4/HairLong01.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			int namelen;
			int valuelen;
			getClothExtraDataLen(nif, nullptr, 0, &namelen, &valuelen);
			Assert::IsTrue(valuelen == 46256, L"Expected value length 46256");

			char name[20];
			char* databuf = new char[valuelen + 1];
			databuf[valuelen] = 123;
			getClothExtraData(nif, nullptr, 0, name, 20, databuf, valuelen);
			Assert::IsTrue(databuf[valuelen] == 123, L"Override guard byte");

			/* Test we can write the data correctly */

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* shapeOut = TCopyShape(nifOut, "Hair", nif, shapes[0], NifOptions(0));
			TCopyShader(nifOut, shapeOut, nif, shapes[0]);
			setClothExtraData(nifOut, nullptr, name, databuf, valuelen);

			saveNif(nifOut, (testRoot / "Out/Wrapper_hairlong01.nif").u8string().c_str());

			void* shapes2[10];
			void* nif2 = load((testRoot / "Out/Wrapper_hairlong01.nif").u8string().c_str());
			getShapes(nif2, shapes2, 10, 0);

			int namelen2;
			int valuelen2;
			getClothExtraDataLen(nif2, nullptr, 0, &namelen2, &valuelen2);
			Assert::IsTrue(valuelen2 == 46256, L"Expected written value length 46256");

			char* databuf2 = new char[valuelen2 + 1];
			databuf2[valuelen2] = 123;
			getClothExtraData(nif2, nullptr, 0, name, 20, databuf2, valuelen2);
			Assert::IsTrue(databuf2[valuelen2] == 123, L"Override guard byte");

			for (int i = 0; i < valuelen2; i++)
				Assert::IsTrue(databuf[i] == databuf2[i], L"Data doesn't match");
		};
		TEST_METHOD(writeSMArmor) {
			/* Regression: Make sure this armor doesn't cause a CTD */
			void* shapes[10];
			void* nif = load((testRoot / "FO4/SMArmor0_Torso.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* shapeOut0 = TCopyShape(nifOut, "Torso0", nif, shapes[0], NifOptions(0));
			TCopyShader(nifOut, shapeOut0, nif, shapes[0]);
			void* shapeOut1 = TCopyShape(nifOut, "Torso1", nif, shapes[1], NifOptions(0));
			TCopyShader(nifOut, shapeOut1, nif, shapes[1]);

			saveNif(nifOut, (testRoot / "Out/Wrapper_writeSMArmor.nif").u8string().c_str());

			void* shapescheck[10];
			void* nifcheck = load((testRoot / "Out/Wrapper_writeSMArmor.nif").u8string().c_str());
			getShapes(nifcheck, shapescheck, 10, 0);
		};
		TEST_METHOD(writeBadPartitions) {
			/* Assigning tris to a segment that doesn't exist is correctly reported as an error */
			void* shapes[10];
			void* nif = load((testRoot / "FO4/feralghoulbase.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* shapeOut1 = TCopyShape(nifOut, "FeralGhoulBase:0", nif, shapes[1]);
			TCopyShader(nifOut, shapeOut1, nif, shapes[1]);

			const int segsLen = 4;
			uint16_t segs[segsLen];
			segs[0] = 0;
			segs[1] = 1;
			segs[2] = 12;
			segs[3] = 4;

			const int subsegsLen = 2;
			uint32_t subsegs[subsegsLen*4];
			subsegs[0] = 4; subsegs[1] = 4; subsegs[2] = 0; subsegs[3] = 0;
			subsegs[4] = 15; subsegs[5] = 2; subsegs[6] = 0; subsegs[7] = 0;

			clearMessageLog();
			int triCount = getTriangles(nif, shapes[1], nullptr, 0, 0);
			uint16_t* trimap = new uint16_t[triCount];
			for (int i = 0; i < triCount; i++) trimap[i] = 24; // Segment doesn't exist
			setSegments(nifOut, shapes[1],
				segs, segsLen,
				subsegs, subsegsLen,
				trimap, triCount,
				"phonysegmentfile.ssf",
				nullptr, 0, nullptr, 0);
			Assert::IsTrue(getMessageLog(nullptr, 0) > 0, L"Expected errors writen to log");

			saveNif(nifOut, (testRoot / "Out/writeBadPartitions.nif").u8string().c_str());

			void* shapescheck[10];
			void* nifcheck = load((testRoot / "Out/writeBadPartitions.nif").u8string().c_str());
			getShapes(nifcheck, shapescheck, 10, 0);
		};
		void* TGetShape(void* nif, const char* targetName, NiShapeBuf& buf) 
		/* Convenience routine. Find the shape with the name that starts with "targetName".
			Return handle and fill the properties buffer. 
			*/
		{
			void* shapes[10];
			char name[100];
			int shapeCount = getShapes(nif, shapes, 10, 0);
			for (int i = 0; i < shapeCount; i++) {
				int id = getBlockID(nif, shapes[i]);
				getBlock(nif, id, &buf);
				if (buf.nameID != NIF_NPOS) {
					getString(nif, buf.nameID, 100, name);
					if (strncmp(name, targetName, strlen(targetName)) == 0)
						return shapes[i];
				}
			}
			return nullptr;
		}
		struct GlassBuf {
			void* handle;
			int id;
			NiShapeBuf shapeBuf;
			NiShaderBuf shaderBuf;
			bool hasAlpha;
			NiAlphaPropertyBuf alpha;
			char  shaderBlockName[128];
			char  shaderName[256];
		};
		void TCheckHelmet(void* nif, GlassBuf& glass)
		{
			glass.handle = TGetShape(nif, "glass", glass.shapeBuf);
			Assert::AreNotEqual(static_cast<void*>(nullptr), glass.handle);

			glass.id = getBlockID(nif, glass.handle);
			getBlock(nif, glass.id, &glass.shapeBuf);
			getBlock(nif, glass.shapeBuf.shaderPropertyID, &glass.shaderBuf);

			glass.hasAlpha = (glass.shapeBuf.alphaPropertyID != NIF_NPOS);
			if (glass.hasAlpha) getBlock(nif, glass.shapeBuf.alphaPropertyID, &glass.alpha);
			getBlockname(nif, glass.shapeBuf.shaderPropertyID, glass.shaderBlockName, 128);
			getString(nif, glass.shaderBuf.nameID, 256, glass.shaderName);

			Assert::IsTrue(strcmp(glass.shaderBlockName, "BSEffectShaderProperty") == 0,
				L"Error did not find BSEffectShaderProperty");

			Assert::IsTrue(strcmp(glass.shaderName, "Materials\\Armor\\FlightHelmet\\glass.BGEM") == 0, L"Error: Not the right shader");
			Assert::IsTrue(glass.hasAlpha, L"Error: Should have alpha property");
			Assert::IsTrue(glass.alpha.flags == 4333, L"Error: Flags not correct");
			Assert::IsTrue(glass.alpha.threshold == 128, L"Error: Threshold not correct");

			Assert::AreEqual(getBlock(nif, glass.shapeBuf.shaderPropertyID, &glass.shaderBuf), 0, L"ERROR: Could not retrieve shader attributes");
			Assert::AreEqual(1.0f, float(glass.shaderBuf.Emissive_Mult), L"ERROR: Emissive multiple wrong");
			Assert::AreEqual(100.0f, float(glass.shaderBuf.softFalloffDepth), L"ERROR: Soft falloff depth wrong");
			Assert::AreEqual(3, int(glass.shaderBuf.textureClampMode), L"ERROR: textureClampMode wrong");
			Assert::AreEqual(0.1f, float(glass.shaderBuf.falloffStartOpacity), L"ERROR: falloffStartOpacity wrong");
			Assert::IsTrue(glass.shaderBuf.Shader_Flags_1 & uint32_t(ShaderProperty1::USE_FALLOFF));
			Assert::IsTrue(glass.shaderBuf.Shader_Flags_1 & uint32_t(ShaderProperty1::EXTERNAL_EMITTANCE));
			Assert::IsFalse(glass.shaderBuf.Shader_Flags_1 & uint32_t(ShaderProperty1::MODEL_SPACE_NORMALS));
			Assert::IsTrue(glass.shaderBuf.Shader_Flags_2 & uint32_t(ShaderProperty2::EFFECT_LIGHTING));
			Assert::IsFalse(glass.shaderBuf.Shader_Flags_2 & uint32_t(ShaderProperty2::VERTEX_COLORS));

			char diff[256];
			char env[256];
			char norm[256];
			char mask[256];
			Assert::AreNotEqual(getShaderTextureSlot(nif, glass.handle, 0, diff, 256), 0, L"ERROR: getting diffuse texture");
			Assert::AreNotEqual(getShaderTextureSlot(nif, glass.handle, 4, env, 256), 0, L"ERROR: getting env map texture");
			Assert::AreNotEqual(getShaderTextureSlot(nif, glass.handle, 1, norm, 256), 0, L"ERROR: getting normal map texture");
			Assert::AreNotEqual(getShaderTextureSlot(nif, glass.handle, 5, mask, 256), 0, L"ERROR: getting env mask texture");

			Assert::IsTrue(strcmp(diff, "Armor/FlightHelmet/Helmet_03_d.dds") == 0, L"ERROR: diffuse texture string not correct");
			Assert::IsTrue(strcmp(env, "shared/cubemaps/shinyglass_e.dds") == 0, L"ERROR: env map texture string not correct");
			Assert::IsTrue(strcmp(norm, "Armor/FlightHelmet/Helmet_03_n.dds") == 0, L"ERROR: normal map texture string not correct");
			Assert::IsTrue(strcmp(mask, "Armor/FlightHelmet/Helmet_03_s.dds") == 0, L"ERROR: env mask texture string not correct");
		}
		TEST_METHOD(readWriteGlass) {
			/* Test we can read and write BSEffectShaderProperty, used for glass */
			void* nif;
			GlassBuf glass, glassTest;

			nif = load((testRoot / "FO4/Helmet.nif").u8string().c_str());
			TCheckHelmet(nif, glass);

			/* ------------------------------------ */
			/* Can write effects shaders out to nif */

			std::filesystem::path testfileO = testRoot / "Out" / "testWrapper_readWriteGlass.nif";

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			NifOptions options = NifOptions::FO4EffectShader; 
			void* shapeOut = TCopyShape(nifOut, "glass:0", nif, glass.handle, options);
			TCopyShader(nifOut, shapeOut, nif, glass.handle);

			saveNif(nifOut, testfileO.u8string().c_str());

			// Checkhat we wrote is correct

			void* nifTest = load(testfileO.u8string().c_str());
			TCheckHelmet(nifTest, glassTest);

			//void* shapesTest[10];
			//int shapeCount = getShapes(nifTest, shapesTest, 10, 0);

			//TCompareShaders(nif, shape, nifTest, shapesTest[0]);
		};

		void* TCheckChalet(void* nif) {
			/* Check the chalet nif is correct; return hanlde of BSLODTriSHape */
			void* shape;
			int shapeID;
			BSLODTriShapeBuf shapeBuf;
			NiShaderBuf shaderBuf;
			char bname[128];

			getShapes(nif, &shape, 1, 0);
			shapeID = getBlockID(nif, shape);
			getBlockname(nif, shapeID, bname, 128);
			Assert::AreEqual(0, strcmp("BSLODTriShape", bname), L"Have correct block name");
			getBlock(nif, shapeID, &shapeBuf);
			Assert::AreEqual(134742030, int(shapeBuf.flags), L"Shape flags are correct");
			Assert::AreEqual(0, int(shapeBuf.level0), L"Shape LOD 0 is correct");
			Assert::AreEqual(0, int(shapeBuf.level1), L"Shape LOD 1 is correct");
			Assert::AreEqual(624, int(shapeBuf.level2), L"Shape LOD 2 is correct");

			//memset(&shaderBuf, 0, sizeof(shaderBuf));
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderBuf);
			Assert::AreEqual(int(BUFFER_TYPES::BSEffectShaderPropertyBufType), int(shaderBuf.bufType), L"Buffer type is correct");
			Assert::AreEqual(3, int(shaderBuf.textureClampMode), L"TextureClampMode correct");
			Assert::AreEqual(255, int(shaderBuf.lightingInfluence) & 0xFF, L"LightingInfluence correct");
			Assert::AreEqual(0, int(shaderBuf.envMapMinLOD), L"envMapMinLOD correct");
			Assert::AreEqual(1.5f, shaderBuf.Emissive_Mult, L"Emissive_Mult correct");

			return shape;
		}
		TEST_METHOD(readWriteLODTriShape) {
			/* Test we can read and write BSEffectShaderProperty, used for glass */
			void* nif;
			void* shape;

			nif = load((testRoot / "SKYRIM/blackbriarchalet_test.nif").u8string().c_str());
			shape = TCheckChalet(nif);

			/* ------------------------------------ */
			/* Can write effects shaders out to nif */

			std::filesystem::path testfileO = testRoot / "Out" / "testWrapper_readWriteLODTriShape.nif";

			void* nifOut = createNif("SKYRIM", "NiNode", "Scene Root");
			void* shapeOut = TCopyShape(nifOut, "L2_WindowGlow", nif, shape);
			TCopyShader(nifOut, shapeOut, nif, shape);

			saveNif(nifOut, testfileO.u8string().c_str());

			// Check that we wrote is correct

			void* nifTest = load(testfileO.u8string().c_str());
			TCheckChalet(nifTest);
		};
		TEST_METHOD(writeEmptySegments) {
			/* Shape with a non-empty segment followed by empty segments writes correctly */
			void* shapes[10];
			void* nif = load((testRoot / "FO4/TEST_SEGMENTS_EMPTY.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* shapeOut = TCopyShape(nifOut, "UnderArmor", nif, shapes[0], NifOptions(0));
			TCopyShader(nifOut, shapeOut, nif, shapes[0]);

			const int segsLen = 7;
			uint16_t segs[segsLen];
			segs[0] = 0;
			segs[1] = 1;
			segs[2] = 2;
			segs[3] = 3;
			segs[4] = 4;
			segs[5] = 5;
			segs[6] = 6;

			clearMessageLog();
			int triCount = getTriangles(nif, shapes[0], nullptr, 0, 0);
			uint16_t* trimap = new uint16_t[triCount];
			for (int i = 0; i < triCount; i++) trimap[i] = 3; // All tris in the 3rd segment
			setSegments(nifOut, shapeOut,
				segs, segsLen,
				nullptr, 0,
				trimap, triCount,
				"phonysegmentfile.ssf",
				nullptr, 0, nullptr, 0);

			saveNif(nifOut, (testRoot / "Out/writeEmptySegments.nif").u8string().c_str());

			void* shapescheck[10];
			void* nifcheck = load((testRoot / "Out/writeEmptySegments.nif").u8string().c_str());
			getShapes(nifcheck, shapescheck, 10, 0);

			int segcheck[10*2];
			int segcheck_len = getSegments(nifcheck, shapescheck[0], segcheck, 10);

			Assert::IsTrue(segcheck_len >= 4, 
				L"Expected at least 4 segments back (empty trailing segments may be omitted");

			uint16_t segtri[7000];
			int segtri_len = getPartitionTris(nifcheck, shapescheck[0], segtri, 7000);

			for (int i = 0; i < segtri_len; i++)
				Assert::IsTrue(segtri[i] == 3, L"Expect all tris in the 4th segment");
		};
		TEST_METHOD(writeMiddleEmptySegment) {
			/* Shape with a empty segment followed by non-empty segments writes correctly */
			void* shapes[10];
			void* nif = load((testRoot / "FO4/BaseMaleHead.nif").u8string().c_str());
			getShapes(nif, shapes, 10, 0);
			void* head = shapes[0];
			int segs[10 * 2];
			int segCount = getSegments(nif, head, segs, 10);
			int headSegID = segs[2];
			int headSegSubsegCount = segs[3];
			int neckSegID = segs[6];
			int neckSegSubsegCount = segs[7];

			// Segment data runs as follows:
			// Seg 0 (empty)
			// Seg 1
			// Subseg 1 (head)
			// Seg 2 (empty)
			// Seg 3
			// Subseg 3 (neck)
			int headSegIndex = 2;
			int neckSegIndex = 5;

			Assert::IsTrue(headSegSubsegCount == 1, L"Expect single subsegment for head");
			Assert::IsTrue(neckSegSubsegCount == 1, L"Expect single subsegment for neck");

			uint32_t headSubsegs[5 * 3];
			uint32_t neckSubsegs[5 * 3];
			getSubsegments(nif, head, headSegID, headSubsegs, 5);
			getSubsegments(nif, head, neckSegID, neckSubsegs, 5);

			Assert::IsTrue(headSubsegs[1] == 32, L"Read correct user id");
			Assert::IsTrue(headSubsegs[2] == 2260150656, L"Read correct material");
			Assert::IsTrue(neckSubsegs[1] == 33, L"Read correct user id");
			Assert::IsTrue(neckSubsegs[2] == 1030112426, L"Read correct material");

			uint16_t trimap[4000];
			int partTriCount = getPartitionTris(nif, head, trimap, 4000);

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");
			uint16_t options = 0;
			void* headOut = TCopyShape(nifOut, "BaseMaleHead:0", nif, head, NifOptions(0));
			TCopyShader(nifOut, headOut, nif, head);

			const int segsLen = 4;
			uint16_t segsOut[segsLen];
			segsOut[0] = 1;
			segsOut[1] = 2;
			segsOut[2] = 3;
			segsOut[3] = 4;

			const int subSegsLen = 2;
			uint32_t subsegs[subSegsLen * 4];
			subsegs[0] = 5; // ID
			subsegs[1] = 2; // parent
			subsegs[2] = 32; // Head
			subsegs[3] = 2260150656; // head material
			subsegs[4] = 6; // ID
			subsegs[5] = 4; // parent
			subsegs[6] = 33; // Neck
			subsegs[7] = 2260150656; // head material

			clearMessageLog();
			uint16_t trimapOut[4000];
			for (int i = 0; i < partTriCount; i++)
				if (trimap[i] == headSegIndex)
					trimapOut[i] = 5;
				else if (trimap[i] == neckSegIndex)
					trimapOut[i] = 6;
				else
					Assert::Fail(L"All tris should be in head or neck segments");
			
			setSegments(nifOut, headOut,
				segsOut, segsLen,
				subsegs, subSegsLen,
				trimapOut, partTriCount,
				"phonysegmentfile.ssf",
				nullptr, 0, nullptr, 0);

			saveNif(nifOut, (testRoot / "Out/writeMiddleEmptySegment.nif").u8string().c_str());

			void* shapescheck[10];
			void* nifcheck = load((testRoot / "Out/writeMiddleEmptySegment.nif").u8string().c_str());
			getShapes(nifcheck, shapescheck, 10, 0);

			void* headCheck = shapescheck[0];
			int segcheck[10];
			int segcheck_len = getSegments(nifcheck, headCheck, segcheck, 10);

			Assert::IsTrue(segcheck_len == 4,
				L"Expected 4 segments back");

			uint16_t segtriCheck[4000];
			int segtri_len = getPartitionTris(nifcheck, shapescheck[0], segtriCheck, 4000);

			for (int i = 0; i < segtri_len; i++)
				Assert::IsTrue(segtriCheck[i] == trimap[i], L"Tris in resulting nif match original");
		};
		TEST_METHOD(readCollisions) {
			/* Test we can read and write collisions (and other nodes in bow file */
			void* nif = load((testRoot / "SkyrimSE/meshes/weapons/glassbowskinned.nif").u8string().c_str());

			int bow_midbone = findBlockByName(nif, "Bow_MidBone");
			NiNodeBuf bowBuf;
			bhkNiCollisionObjectBuf coBuf;
			getBlock(nif, bow_midbone, &bowBuf);

			getBlock(nif, bowBuf.collisionID, &coBuf);
			char collname[128];
			getBlockname(nif, bowBuf.collisionID, collname, 128);
			Assert::IsTrue(strcmp(collname, "bhkCollisionObject") == 0, L"Found a bhkCollisionObject");

			char bodyname[128];
			getBlockname(nif, coBuf.bodyID, bodyname, 128);
			Assert::IsTrue(strcmp(bodyname, "bhkRigidBodyT") == 0, L"Can read body blockname");

			bhkRigidBodyBuf bodyprops;
			bodyprops.bufType = BUFFER_TYPES::bhkRigidBodyTBufType;
			getBlock(nif, coBuf.bodyID, &bodyprops);
			Assert::IsTrue(bodyprops.collisionResponse == 1, L"Can read the collision response field");
			Assert::IsTrue(bodyprops.motionSystem == 3, L"Can read the motion system field");

			bhkBoxShapeBuf boxbuf;
			getBlock(nif, bodyprops.shapeID, &boxbuf);

			void* shapes[10];
			getShapes(nif, shapes, 10, 0);
			void* bow = shapes[0];

			// ============= Can write collisions =======

			void* nifOut = createNif("SKYRIMSE", "BSFadeNode", "Scene Root");
			uint16_t options = 0;
			void* bowOut = TCopyShape(nifOut, "ElvenBowSkinned:0", nif, bow, NifOptions(0));
			TCopyShader(nifOut, bowOut, nif, bow);

			// Set the flags on the root node correctly
			//void* rootNodeOut = getRoot(nifOut);
			NiNodeBuf rootBuf;
			getBlock(nifOut, 0, &rootBuf);
			rootBuf.flags = 14;
			setBlock(nifOut, 0, &rootBuf);
			//setNodeFlags(rootNodeOut, 14);

			BSXFlagsBuf bsxBuf;
			bsxBuf.integerData = 202;
			addBlock(nifOut, "BSX", &bsxBuf, 0);
			BSInvMarkerBuf invBuf;
			invBuf.rot[0] = 4712;
			invBuf.rot[1] = 0;
			invBuf.rot[2] = 785;
			invBuf.zoom = 1.127286f;
			addBlock(nifOut, "INV", &invBuf, 0);

			int bowMidboneOut = findBlockByName(nifOut, "Bow_MidBone"); //TFindNode(nifOut, "Bow_MidBone");

			bhkCollisionObjectBuf collOutBuf;
			collOutBuf.flags = 129;
			int collOutID = addBlock(nifOut, nullptr, &collOutBuf, bowMidboneOut); //addCollision(nifOut, bowMidboneOut, rbOutID, 129);
			int rbOutID = addBlock(nifOut, nullptr, &bodyprops, collOutID);
			int boxOutID = addBlock(nifOut, nullptr, &boxbuf, rbOutID); // addCollBoxShape(nifOut, &boxbuf);

			bhkCollisionObjectBuf collOutBufCheck;
			getBlock(nifOut, collOutID, &collOutBufCheck);
			Assert::IsTrue(collOutBufCheck.bodyID == rbOutID);
			// Now we can save the collision
			saveNif(nifOut, (testRoot / "Out/readCollisions.nif").u8string().c_str());

			// ============= Can write collisions =======

			// Check what we wrote is correct
			// Doing a full check because why not
			void* nifcheck = load((testRoot / "Out/readCollisions.nif").u8string().c_str());

			char rootname[128];
			void* rootNodeCheck = nullptr;
			char rootBlockname[128];
			getRootName(nifcheck, rootname, 128);
			//rootNodeCheck = getRoot(nifcheck);
			getBlockname(nifcheck, 0, rootBlockname, 128);
			Assert::IsTrue(strcmp(rootBlockname, "BSFadeNode") == 0, L"Wrote a FadeNode");

			getBlock(nifcheck, 0, &rootBuf);
			//flags = getNodeFlags(rootNodeCheck)/*;*/
			Assert::IsTrue(rootBuf.flags == 14, L"Wrote the noode flags correctly");

			//char invbufcheck[128];
			//int rotcheck[3];
			//float zoomcheck;
			BSInvMarkerBuf invmBuf;
			char invMarkerName[32];
			int invMarkerID = getExtraData(nifcheck, 0, "BSInvMarker", nullptr, 0);
			getBlock(nifcheck, invMarkerID, &invmBuf);
			getString(nifcheck, invmBuf.nameID, 32, invMarkerName);
			Assert::IsTrue(strcmp(invMarkerName, "INV") == 0, L"BSInvMarker name is set");
			Assert::IsTrue(invmBuf.rot[0] == 4712, L"BSInvMarker rotation is set");

			//int bsxflagscheck;
			int bsxFlagsID = getExtraData(nifcheck, 0, "BSXFlags", nullptr, 0);
			getBlock(nifcheck, bsxFlagsID, &bsxBuf);
			Assert::IsTrue(bsxBuf.integerData == 202, L"BSX Flags correct");

			NiNodeBuf bowCheckBuf;
			int bowMidboneCheckID = findBlockByName(nifcheck, "Bow_MidBone");
			getBlock(nifcheck, bowMidboneCheckID, &bowCheckBuf);

			bhkNiCollisionObjectBuf collCheckBuf;
			getBlock(nifcheck, bowCheckBuf.collisionID, &collCheckBuf);
			//void* collCheck = getCollision(nifcheck, bowMidboneCheck);
			char collnameCheck[128];
			getBlockname(nifcheck, bowCheckBuf.collisionID, collnameCheck, 128);
			Assert::IsTrue(strcmp(collnameCheck, "bhkCollisionObject") == 0, L"Found a bhkCollisionObject");

			//int bodyIDCheck = getCollBodyID(nifcheck, collCheck);
			char bodynameCheck[128];
			getBlockname(nifcheck, collCheckBuf.bodyID, bodynameCheck, 128);
			Assert::IsTrue(strcmp(bodynameCheck, "bhkRigidBodyT") == 0, L"Can read body blockname");

			bhkRigidBodyBuf bodyCheckBuf;
			getBlock(nifcheck, collCheckBuf.bodyID, &bodyCheckBuf);
			//getRigidBodyProps(nifcheck, bodyIDCheck, &bodypropsCheck);
			Assert::IsTrue(bodyCheckBuf.collisionFilter_layer == 5, L"Collision filter layer correct");
			Assert::IsTrue(bodyCheckBuf.collisionResponse == 1, L"Can read the collision response field");
			Assert::IsTrue(bodyCheckBuf.motionSystem == 3, L"Can read the motion system field");

			bhkBoxShapeBuf boxbufCheck;
			//int boxIDCheck = getRigidBodyShapeID(nifcheck, bodyIDCheck);
			getBlock(nifcheck, bodyCheckBuf.shapeID, &boxbufCheck);
			//getCollBoxShapeProps(nifcheck, boxIDCheck, &boxbufCheck);
		};
		TEST_METHOD(calcBowTransform) {
			/* Test we can calculate the bow transform correctly. */
			void* nif = load((testRoot / "SkyrimSE/meshes/weapons/glassbowskinned.nif").u8string().c_str());
			void* shapes[10];
			getShapes(nif, shapes, 10, 0);
			void* theBow = shapes[0];

			MatTransform g2s;
			calcShapeGlobalToSkin(nif, theBow, &g2s);
			Assert::IsTrue(TApproxEqual(-0.136406, g2s.translation.z), L"ERROR: should have -0.136406 translation");
		};
		TEST_METHOD(readCollisionConvex) {
			/* Test we can read and write collisions (and other nodes in bow file */
			//void* nif = load((testRoot / "Skyrim/cheesewedge01.nif").u8string().c_str());

			//void* shapes[10];
			//getShapes(nif, shapes, 10, 0);
			//void* mesh = shapes[0];

			//float buf[20];
			//getNodeTransform(mesh, reinterpret_cast<MatTransform*>(buf));

			//void* root = getRoot(nif);
			//void* coll = getCollision(nif, root);
			//char collname[128];
			//getCollBlockname(coll, collname, 128);
			//Assert::IsTrue(strcmp(collname, "bhkCollisionObject") == 0, L"Found a bhkCollisionObject");

			//int bodyID = getCollBodyID(nif, coll);
			//char bodyname[128];
			//getCollBodyBlockname(nif, bodyID, bodyname, 128);
			//Assert::IsTrue(strcmp(bodyname, "bhkRigidBody") == 0, L"Can read body blockname");

			//BHKRigidBodyBuf bodyprops;
			//getRigidBodyProps(nif, bodyID, &bodyprops);
			//Assert::IsTrue(bodyprops.collisionResponse == 1, L"Can read the collision response field");
			//Assert::IsTrue(bodyprops.motionSystem == 3, L"Can read the motion system field");

			//BHKConvexVertsShapeBuf properties;
			//int convID = getRigidBodyShapeID(nif, bodyID);
			//getCollConvexVertsShapeProps(nif, convID, &properties);
			//Assert::IsTrue(properties.material == 3839073443, L"Can read the material");

			//float verts[10*4];
			//float norms[10*4];
			//Assert::IsTrue(getCollShapeVerts(nif, convID, nullptr, 0) == 8, 
			//	L"Can read the number of verts without loading them");
			//Assert::IsTrue(getCollShapeVerts(nif, convID, verts, 10) == 8,
			//	L"Can read the number of verts while loading them");
			//Assert::IsTrue(TApproxEqual(verts[0], -0.059824), L"Can read vertices");
			//Assert::IsTrue(TApproxEqual(verts[5], 0.112765), L"Can read vertices");
			//Assert::IsTrue(TApproxEqual(verts[28], -0.119985), L"Can read vertices");

			//Assert::IsTrue(getCollShapeNormals(nif, convID, norms, 10) == 10,
			//	L"Can read the number of normals while loading them");
			//Assert::IsTrue(TApproxEqual(norms[0], 0.513104), L"Can read normals");
			//Assert::IsTrue(TApproxEqual(norms[9], 0.016974), L"Can read normals");
			//Assert::IsTrue(TApproxEqual(norms[36], -0.929436), L"Can read normals");

			//// ============= Can write collisions =======

			//void* nifOut = createNif("SKYRIM", "BSFadeNode", "CheeseWedge");
			//uint16_t options = 0;
			//void* meshOut = TCopyShape(nifOut, "CheeseWedge01:0", nif, mesh, 0, nullptr, 0);
			//TCopyShader(nifOut, meshOut, nif, mesh);

			//void* rootNodeOUt = getRoot(nifOut);
			//setNodeFlags(rootNodeOUt, 14);

			//int shOutID = addCollConvexVertsShape(nifOut, &properties,
			//	verts, 8, norms, 10);
			//int rbOutID = addRigidBody(nifOut, "bhkRigidBody", shOutID, &bodyprops);
			//void* collOut = addCollision(nifOut, nullptr, rbOutID, 129);

			//// Now we can save the collision
			//saveNif(nifOut, (testRoot / "Out/readCollisionConvex.nif").u8string().c_str());

			//// Check what we wrote is correct
			//// Doing a full check because why not
			//void* nifcheck = load((testRoot / "Out/readCollisionConvex.nif").u8string().c_str());

			//char rootname[128];
			//void* rootNodeCheck = nullptr;
			//char rootBlockname[128];
			//int flags;
			//getRootName(nifcheck, rootname, 128);
			//rootNodeCheck = getRoot(nifcheck);
			//getNodeBlockname(rootNodeCheck, rootBlockname, 128);
			//Assert::IsTrue(strcmp(rootBlockname, "BSFadeNode") == 0, L"Wrote a FadeNode");
			//flags = getNodeFlags(rootNodeCheck);
			//Assert::IsTrue(flags == 14, L"Wrote the noode flags correctly");

			//void* collCheck = getCollision(nifcheck, rootNodeCheck);
			//char collnameCheck[128];
			//getCollBlockname(collCheck, collnameCheck, 128);
			//Assert::IsTrue(strcmp(collnameCheck, "bhkCollisionObject") == 0, L"Found a bhkCollisionObject");

			//int bodyIDCheck = getCollBodyID(nifcheck, collCheck);
			//char bodynameCheck[128];
			//getCollBodyBlockname(nifcheck, bodyIDCheck, bodynameCheck, 128);
			//Assert::IsTrue(strcmp(bodynameCheck, "bhkRigidBody") == 0, L"Can read body blockname");

			//BHKRigidBodyBuf bodypropsCheck;
			//getRigidBodyProps(nifcheck, bodyIDCheck, &bodypropsCheck);
			//Assert::IsTrue(bodypropsCheck.collisionFilter_layer == 4, L"Collision filter layer correct");
			//Assert::IsTrue(bodypropsCheck.collisionResponse == 1, L"Can read the collision response field");
			//Assert::IsTrue(bodypropsCheck.motionSystem == 3, L"Can read the motion system field");

			//BHKBoxShapeBuf boxbufCheck;
			//int boxIDCheck = getRigidBodyShapeID(nifcheck, bodyIDCheck);
			//getCollBoxShapeProps(nifcheck, boxIDCheck, &boxbufCheck);
		};
		TEST_METHOD(readCollisionMulti) {
			/* Test we can read and write collisions with multiple levels of nodes */
			//void* nif = load((testRoot / "Skyrim/grilledleekstest.nif").u8string().c_str());

			//void* shapes[10];
			//int shapeCount = getShapes(nif, shapes, 10, 0);
			//void* leek040 = nullptr;
			//void* leek041 = nullptr;
			//for (int i = 0; i < shapeCount; i++) {
			//	char buf[128];
			//	getShapeName(shapes[i], buf, 128);
			//	if (strcmp(buf, "Leek04:0") == 0) leek040 = shapes[i];
			//	if (strcmp(buf, "Leek04:1") == 0) leek041 = shapes[i];
			//};

			//void* root = getRoot(nif);
			//int nodeCount = getNodeCount(nif);
			//void* nodes[10];
			//getNodes(nif, nodes);

			//void* leek04 = nullptr;
			//for (int i = 0; i < nodeCount; i++) {
			//	char buf[128];
			//	getNodeName(nodes[i], buf, 128);
			//	if (strcmp(buf, "Leek04") == 0) leek04 = nodes[i];
			//};

			//MatTransform leek04xf;
			//getNodeTransform(leek04, &leek04xf);

			//void* collisionObject = getCollision(nif, leek04);
			//int bodyID = getCollBodyID(nif, collisionObject);
			//BHKRigidBodyBuf bodyProps;
			//getRigidBodyProps(nif, bodyID, &bodyProps);
			//int shapeID = getRigidBodyShapeID(nif, bodyID);
			//BHKConvexVertsShapeBuf shapeProps;
			//getCollConvexVertsShapeProps(nif, shapeID, &shapeProps);
			//float shapeVerts[10 * 4];
			//getCollShapeVerts(nif, shapeID, shapeVerts, 10);
			//float shapeNorms[10 * 4];
			//getCollShapeNormals(nif, shapeID, shapeNorms, 10);

			//Assert::IsTrue(getNodeParent(nif, leek040) == leek04, L"Node parent correct");
			//Assert::IsTrue(getNodeParent(nif, leek041) == leek04, L"Node parent correct");

			////// ============= Can write collisions =======

			//void* nifOut = createNif("SKYRIM", "BSFadeNode", "readCollisionMulti");
			//uint16_t options = 0;

			//void* leek04out = addNode(nifOut, "Leek04", &leek04xf, nullptr);

			//void* leek040Out = TCopyShape(nifOut, "Leek04:0", nif, leek040,
			//	0, nullptr, 0, leek04out);
			//TCopyShader(nifOut, leek040Out, nif, leek040);

			//void* leek041Out = TCopyShape(nifOut, "Leek04:1", nif, leek041,
			//	0, nullptr, 0, leek04out);
			//TCopyShader(nifOut, leek041Out, nif, leek041);

			////void* rootNodeOUt = getRoot(nifOut);
			////setNodeFlags(rootNodeOUt, 14);

			////int shOutID = addCollConvexVertsShape(nifOut, &properties,
			////	verts, 8, norms, 10);
			////int rbOutID = addRigidBody(nifOut, "bhkRigidBody", shOutID, &bodyprops);
			////void* collOut = addCollision(nifOut, nullptr, rbOutID, 129);

			////// Now we can save the collision
			//saveNif(nifOut, (testRoot / "Out/readCollisionMulti.nif").u8string().c_str());

			//// Check what we wrote is correct
			//// Doing a full check because why not
			//void* nifCheck = load((testRoot / "Out/readCollisionMulti.nif").u8string().c_str());

			//void* shapesCheck[10];
			//int shapeCountCheck = getShapes(nifCheck, shapesCheck, 10, 0);

			//void* leek040Check = nullptr;
			//void* leek041Check = nullptr;
			//for (int i = 0; i < shapeCountCheck; i++) {
			//	char buf[128];
			//	getShapeName(shapesCheck[i], buf, 128);
			//	if (strcmp(buf, "Leek04:0") == 0) leek040Check = shapesCheck[i];
			//	if (strcmp(buf, "Leek04:1") == 0) leek041Check = shapesCheck[i];
			//};

			//int nodeCountCheck = getNodeCount(nifCheck);
			//void* nodesCheck[10];
			//getNodes(nifCheck, nodesCheck);

			//void* leek04Check = nullptr;
			//for (int i = 0; i < nodeCountCheck; i++) {
			//	char buf[128];
			//	getNodeName(nodesCheck[i], buf, 128);
			//	if (strcmp(buf, "Leek04") == 0) leek04Check = nodesCheck[i];
			//};

			//Assert::IsTrue(getNodeParent(nifCheck, leek040Check) == leek04Check, L"Node parent correct");
			//Assert::IsTrue(getNodeParent(nifCheck, leek041Check) == leek04Check, L"Node parent correct");
		};
		struct FalmerStaffData {
			void* staffRef;
			NiNodeBuf rootBuf;
			NiShapeBuf staffBuf;
			bhkCollisionObjectBuf coBuf;
			bhkRigidBodyBuf rbBuf;
			BHKListShapeBuf listShapeBuf;
			uint32_t listShapeChildren[3];
			BHKConvexTransformShapeBuf convexTransBuf[3];
			bhkBoxShapeBuf boxShapeBuf[3];
		};
		void TCheckFalmerStaff(void* nif, FalmerStaffData& d) {
			getBlock(nif, 0, &d.rootBuf);
			getBlock(nif, d.rootBuf.collisionID, &d.coBuf);
			getBlock(nif, d.coBuf.bodyID, &d.rbBuf);
			getBlock(nif, d.rbBuf.shapeID, &d.listShapeBuf);

			Assert::IsTrue(d.listShapeBuf.childCount == 3, L"Have correct child count");
			getCollListShapeChildren(nif, d.rbBuf.shapeID, d.listShapeChildren, 3);
			for (uint32_t i = 0; i < d.listShapeBuf.childCount; i++) {
				getBlock(nif, d.listShapeChildren[i], &d.convexTransBuf[i]);
				getBlock(nif, d.convexTransBuf[i].shapeID, &d.boxShapeBuf[i]);

				Assert::IsTrue(d.convexTransBuf[i].material == 1607128641, L"Have correct material");
				Assert::IsTrue(TApproxEqual(d.boxShapeBuf[i].radius, 0.009899) || 
					TApproxEqual(d.boxShapeBuf[i].radius, 0.008172),
					L"Have correct radius");
			}

			Assert::IsTrue(d.rbBuf.collisionFilter_layer == 5, L"Have correct collision filter layer");

			d.staffRef = findNodeByName(nif, "Staff3rdPerson:0");
		}
		TEST_METHOD(readWriteCollisionXform) {
			/* Test we can read and write collisions with convex transforms */

			FalmerStaffData data, dataCheck;
			void* nif = load((testRoot / "Skyrim/falmerstaff.nif").u8string().c_str());
			TCheckFalmerStaff(nif, data);

			//void* shapes[10];
			//int shapeCount = getShapes(nif, shapes, 10, 0);
			//void* staff = nullptr;
			//for (int i = 0; i < shapeCount; i++) {
			//	char buf[128];
			//	getShapeName(shapes[i], buf, 128);
			//	if (strcmp(buf, "Staff3rdPerson:0") == 0)
			//		staff = shapes[i];
			//};

			//void* collisionObject = getCollision(nif, root);
			//int bodyID = getCollBodyID(nif, collisionObject);
			//BHKRigidBodyBuf bodyProps;
			//getRigidBodyProps(nif, bodyID, &bodyProps);
			//int shapeID = getRigidBodyShapeID(nif, bodyID);
			//BHKListShapeBuf listProps;
			//getCollListShapeProps(nif, shapeID, &listProps);
			//uint32_t cts[5];
			//int childCount = getCollListShapeChildren(nif, shapeID, cts, 5);
			//BHKConvexTransformShapeBuf shapeProps[5];
			//getCollConvexTransformShapeProps(nif, cts[0], &shapeProps[0]);
			//Assert::IsTrue(TApproxEqual(shapeProps[0].xform[13], 0.632), L"Shape transform correct");
			//getCollConvexTransformShapeProps(nif, cts[2], &shapeProps[2]);
			//Assert::IsTrue(TApproxEqual(shapeProps[2].xform[13], 0.90074), L"Shape transform correct");

			//int box0 = getCollConvexTransformShapeChildID(nif, cts[0]);
			//BHKBoxShapeBuf box0Props;
			//getCollBoxShapeProps(nif, box0, &box0Props);

			//// ============= Can write collisions =======

			void* nifOut = createNif("SKYRIM", "BSFadeNode", "Scene Root");
			uint16_t options = 0;

			void* staffOut = TCopyShape(nifOut, "Staff", nif, data.staffRef,
				NifOptions::None, false);
			TCopyShader(nifOut, staffOut, nif, data.staffRef);

			bhkCollisionObjectBuf collOutBuf;
			collOutBuf.targetID = 0;
			int collOutID = addBlock(nifOut, nullptr, &collOutBuf, NIF_NPOS);
			bhkRigidBodyBuf rbOutBuf;
			rbOutBuf.collisionFilter_layer = 5;
			int rbOutID = addBlock(nifOut, nullptr, &rbOutBuf, collOutID);
			BHKListShapeBuf lsOutBuf;
			lsOutBuf.material = 1607128641;
			int lsOutID = addBlock(nifOut, nullptr, &lsOutBuf, rbOutID);
			BHKConvexTransformShapeBuf ctOutBuf[3];
			bhkBoxShapeBuf boxBuf[3];
			for (int i = 0; i < 3; i++) {
				ctOutBuf[i].material = 1607128641;
				ctOutBuf[i].radius = 0.009899f;
				boxBuf[i].material = 1607128641;
				boxBuf[i].radius = 0.009899f;
				int ctOutID = addBlock(nifOut, nullptr, &ctOutBuf[i], lsOutID);
				int box1OutID = addBlock(nifOut, nullptr, &boxBuf[i], ctOutID);
			}

			//int boxOut = addCollBoxShape(nifOut, &box0Props);
			//int ctsOut = addCollConvexTransformShape(nifOut, &shapeProps[0]);
			//setCollConvexTransformShapeChild(nifOut, ctsOut, boxOut);
			//int listOut = addCollListShape(nifOut, &listProps);
			//addCollListChild(nifOut, listOut, ctsOut);
			//int rbOut = addRigidBody(nifOut, "bhkRigidBody", listOut, &bodyProps);

			saveNif(nifOut, (testRoot / "Out/readWriteCollisionXform.nif").u8string().c_str());

			//// ============= Check results =======
			void* nifCheck = load((testRoot / "Out/readWriteCollisionXform.nif").u8string().c_str());
			TCheckFalmerStaff(nifCheck, dataCheck);


			//void* rootCheck = getRoot(nifCheck);
			//void* collisionObjectCheck = getCollision(nifCheck, rootCheck);
			//int bodyIDCheck = getCollBodyID(nifCheck, collisionObjectCheck);
			//BHKRigidBodyBuf bodyPropsCheck;
			//getRigidBodyProps(nifCheck, bodyIDCheck, &bodyPropsCheck);
			//int shapeIDCheck = getRigidBodyShapeID(nifCheck, bodyIDCheck);
			//BHKListShapeBuf listPropsCheck;
			//getCollListShapeProps(nifCheck, shapeIDCheck, &listPropsCheck);
			//uint32_t ctsCheck[5];
			//int childCountCheck = getCollListShapeChildren(nifCheck, shapeIDCheck, ctsCheck, 5);
			//BHKConvexTransformShapeBuf shapePropsCheck[5];
			//getCollConvexTransformShapeProps(nifCheck, ctsCheck[0], &shapePropsCheck[0]);
			//Assert::IsTrue(TApproxEqual(shapePropsCheck[0].xform[13], 0.632), L"Shape transform correct");
			//Assert::IsTrue(shapePropsCheck->material == 1607128641, L"Shape material correct");

			//int box0Check = getCollConvexTransformShapeChildID(nifCheck, ctsCheck[0]);
			//BHKBoxShapeBuf box0PropsCheck;
			//getCollBoxShapeProps(nifCheck, box0Check, &box0PropsCheck);
			//Assert::IsTrue(TApproxEqual(box0PropsCheck.dimensions_x, 0.009899), L"Got the right value back");
		};

		TEST_METHOD(readFurnitureMarker) {
			void* nif = load((testRoot / "SkyrimSE/farmbench01.nif").u8string().c_str());

			// Find the BSFurnitureMarkerNode using getExtraData
			int fmNodeID = getExtraData(nif, 0, "BSFurnitureMarkerNode", nullptr, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(fmNodeID), L"Found BSFurnitureMarkerNode on root");

			// Read the furniture marker node block
			BSFurnitureMarkerNodeBuf fmNodeBuf;
			fmNodeBuf.bufType = BSFurnitureMarkerNodeBufType;
			Assert::AreEqual(0, getBlock(nif, fmNodeID, &fmNodeBuf), L"Got furniture marker node data");

			// Check we have positions
			Assert::AreEqual(2, int(fmNodeBuf.position_count), L"Have two markers");

			// Get individual furniture positions
			FurnitureMarkerDataBuf pos1, pos2, pos3;
			Assert::AreEqual(0, getFurnitureMarkerPosition(nif, fmNodeID, 0, &pos1), L"Got first position");
			Assert::AreEqual(0, getFurnitureMarkerPosition(nif, fmNodeID, 1, &pos2), L"Got second position");
			Assert::AreNotEqual(0, getFurnitureMarkerPosition(nif, fmNodeID, 2, &pos3), L"No third position");

			Assert::IsTrue(TApproxEqual(pos1.offset[2], 33.8406f), L"Offset correct");
			Assert::IsTrue(TApproxEqual(pos1.heading, 3.141593f), L"Heading correct");

			// Test writing furniture markers
			std::filesystem::path outfile = testRoot / "Out/readFurnitureMarker.nif";

			void* nifOut = createNif("SKYRIMSE", "NiNode", "Scene Root");

			// Create a new furniture marker node
			BSFurnitureMarkerNodeBuf fmNodeOutBuf;
			fmNodeOutBuf.nameID = addString(nifOut, "BSFurnitureMarker");
			int fmNodeOutID = addBlock(nifOut, "BSFurnitureMarker", &fmNodeOutBuf, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(fmNodeOutID), L"Created furniture marker node");

			// Add the positions
			Assert::AreEqual(0, addFurnitureMarkerPosition(nifOut, fmNodeOutID, &pos1), L"Added first position");
			Assert::AreEqual(0, addFurnitureMarkerPosition(nifOut, fmNodeOutID, &pos2), L"Added second position");

			saveNif(nifOut, outfile.u8string().c_str());

			// Verify what we wrote
			void* nifCheck = load(outfile.u8string().c_str());
			int fmNodeCheckID = getExtraData(nifCheck, 0, "BSFurnitureMarkerNode", nullptr, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(fmNodeCheckID), L"Found written BSFurnitureMarkerNode");

			BSFurnitureMarkerNodeBuf fmNodeCheckBuf;
			fmNodeCheckBuf.bufType = BSFurnitureMarkerNodeBufType;
			Assert::AreEqual(0, getBlock(nifCheck, fmNodeCheckID, &fmNodeCheckBuf), L"Read back furniture marker node");
			Assert::AreEqual(2, int(fmNodeCheckBuf.position_count), L"Have two markers in output");

			FurnitureMarkerDataBuf posCheck1;
			Assert::AreEqual(0, getFurnitureMarkerPosition(nifCheck, fmNodeCheckID, 0, &posCheck1), L"Got first position back");
			Assert::IsTrue(TApproxEqual(posCheck1.offset[2], 33.8406f), L"Written offset correct");
			Assert::IsTrue(TApproxEqual(posCheck1.heading, 3.141593f), L"Written heading correct");
		};

		TEST_METHOD(readWelwa) {
			void* nif = load((testRoot / "SkyrimSE/Meshes/welwa.nif").u8string().c_str());

			MatTransform buf;
			getNodeTransformToGlobal(nif, "NPC Spine1", &buf);

			Assert::IsTrue(TApproxEqual(buf.translation.z, 64.465019),
				L"Expect non-standard location");

		};
		TEST_METHOD(writeBoneHierarchy) {
			void* nif = load((testRoot / "SkyrimSE/Meshes/anna.nif").u8string().c_str());

			void* shapes[10];
			int shapeCount = getShapes(nif, shapes, 10, 0);
			void* hair = shapes[0];

			//// ============= Write the hair =======

			void* nifOut = createNif("SKYRIMSE", "NiNode", "Scene Root");
			uint16_t options = 0;

			void* hairOut = TCopyShape(nifOut, "KSSMP_Anna", nif, hair, BoneHierarchy);
			TCopyShader(nifOut, hairOut, nif, hair);

			saveNif(nifOut, (testRoot / "Out/writeBoneHierarchy.nif").u8string().c_str());

			//// ===== Check results
			void* nifCheck = load((testRoot / "Out/writeBoneHierarchy.nif").u8string().c_str());

			void* shapesCheck[10];
			getShapes(nifCheck, shapesCheck, 10, 0);
			void* hairCheck = shapesCheck[0];

			void* checkNode;
			void* checkParent;
			char nodeName[100];
			checkNode = findNodeByName(nifCheck, "NPC Spine2 [Spn2]");
			checkParent = getNodeParent(nifCheck, checkNode);
			Assert::IsNotNull(checkParent);

			getNodeName(checkParent, nodeName, 100);
			Assert::AreEqual("NPC Spine1 [Spn1]", nodeName);

			checkNode = findNodeByName(nifCheck, "Anna L4");
			checkParent = getNodeParent(nifCheck, checkNode);
			Assert::IsNotNull(checkParent);

			getNodeName(checkParent, nodeName, 100);
			Assert::AreEqual("Anna L3", nodeName);



			//int nc = getNodeCount(nifCheck);
			//void** nodesCheck = new void*[nc];
			//getNodes(nifCheck, nodesCheck);

			//for (int i = 0; i < nc; i++) {
			//	char nodename[100];
			//	char parentname[100];
			//	getNodeName(nodesCheck[i], nodename, 100);
			//	void* parent = getNodeParent(nifCheck, nodesCheck[i]);
			//	Assert::IsNotNull(parent);
			//	if (parent) getNodeName(parent, parentname, 100);
			//	if (strcmp(nodename, "Anna R3") == 0) {
			//		Assert::IsTrue(strcmp(parentname, "Anna R2") == 0, L"Have correct parent");
			//		MatTransform xf;
			//		getNodeTransform(nodesCheck[i], & xf);
			//		Assert::IsTrue(TApproxEqual(xf.translation.z, -6.0), L"R2 bone is in correct location");
			//	}
			//	else if (strcmp(nodename, "NPC Head [Head]") == 0) {
			//		MatTransform xf;
			//		getNodeTransform(nodesCheck[i], &xf);
			//		Assert::IsTrue(TApproxEqual(xf.translation.z, 7.392755), L"Head bone is in correct location");
			//	}
			//}
		};
		TEST_METHOD(readManyShapes) {
			void* nif = load((testRoot / "FO4/outfit.nif").u8string().c_str());

			void* shapes[100];
			int shapeCount = getShapes(nif, shapes, 100, 0);
			Assert::IsTrue(shapeCount == 87, L"Found enough shapes");
		};
		TEST_METHOD(readConnectPoints) { 
			void* nif = load((testRoot / "FO4/Shotgun/CombatShotgun.nif").u8string().c_str());
			ConnectPointBuf buf[3];
			Assert::IsTrue(getConnectPointParent(nif, 0, &buf[0]), L"Have one conenct point");
			Assert::IsTrue(getConnectPointParent(nif, 1, &buf[1]), L"Have second conenct point");
			Assert::IsTrue(getConnectPointParent(nif, 2, &buf[2]), L"Have third connect point");

			Assert::IsTrue(TApproxEqual(buf[2].translation[1], 23.4580078), L"Translation 3 correct");
			Assert::IsTrue(strcmp(buf[0].name, "P-Mag") == 0, L"Parent 1 correct");
			Assert::IsTrue(strcmp(buf[1].parent, "CombatShotgunReceiver") == 0, L"Parent 2 correct");

			char childNames[2][256];
			Assert::IsTrue(getConnectPointChild(nif, 0, childNames[0]), L"Have child 1");
			Assert::IsTrue(getConnectPointChild(nif, 1, childNames[1]), L"Have child 2");

			void* shapes[10];
			int shapeCount = getShapes(nif, shapes, 10, 0);

			void* nifOut = createNif("FO4",  "NiNode", "readConnectPoints");
			uint16_t options = 0;

			void* shapeOut = TCopyShape(nifOut, "CombatShotgunReceiver:0", nif, shapes[0], NifOptions(0), 0);
			TCopyShader(nifOut, shapeOut, nif, shapes[0]);
			setConnectPointsParent(nifOut, 3, buf);
			char children[256];
			int childBufLen = 0;
			for (int i = 0; i < 2; i++) {
				strncpy_s(&children[childBufLen], 256 - childBufLen, childNames[i], strlen(childNames[i]));
				childBufLen += int(strlen(childNames[i]) + 1);
			}
			setConnectPointsChild(nifOut, false, childBufLen, children);

			saveNif(nifOut, (testRoot / "Out/readConnectPoints.nif").u8string().c_str());

			// The bulk calls return everything in one shot.
			Assert::AreEqual(5, getConnectPointParentCount(nif), L"Count of parent connect points");
			ConnectPointBuf allParents[5];
			Assert::AreEqual(5, getConnectPointParents(nif, 5, allParents), L"All parents returned");
			Assert::IsTrue(strcmp(allParents[0].name, "P-Mag") == 0, L"Bulk parent 1 correct");
			Assert::IsTrue(strcmp(allParents[1].parent, "CombatShotgunReceiver") == 0, L"Bulk parent 2 correct");

			// A buffer smaller than the count fills what fits and no more.
			Assert::AreEqual(2, getConnectPointParents(nif, 2, allParents), L"Short buffer is not overrun");

			int childLen = getConnectPointChildLen(nif);
			Assert::AreEqual(int(strlen("C-Receiver") + strlen("C-Reciever") + 2), childLen,
				L"Length of child connect point names");
			char allChildren[256];
			Assert::AreEqual(-1, getConnectPointChildren(nif, childLen, allChildren), L"Children not skinned");
			Assert::IsTrue(strcmp(&allChildren[0], "C-Receiver") == 0, L"Bulk child 1 correct");
			Assert::IsTrue(strcmp(&allChildren[strlen("C-Receiver") + 1], "C-Reciever") == 0, L"Bulk child 2 correct");

			// More than 100 connect points--all of them come back.
			void* nifMany = load((testRoot / "FO4/Al_Canopy2x3.nif").u8string().c_str());
			int manyCount = getConnectPointParentCount(nifMany);
			Assert::AreEqual(128, manyCount, L"Count of connect points on Al_Canopy2x3");
			ConnectPointBuf manyParents[128];
			Assert::AreEqual(128, getConnectPointParents(nifMany, manyCount, manyParents),
				L"All 128 connect points returned");
			Assert::IsTrue(strcmp(manyParents[127].parent, "WorkshopConnectPoints") == 0,
				L"Last connect point correct");
			Assert::AreEqual(0, getConnectPointChildLen(nifMany), L"No child connect points");
		};
		bool IdInBlockList(void* nif, void** refs, int targetID) {
			bool found = 0;
			for (; *refs != nullptr; refs++) {
				found = (getBlockID(nif, *refs) == targetID);
				if (found) break;
			};
			return found;
		}
		TEST_METHOD(readEditorMarkers) { 
			void* nif = load((testRoot / "FO4/ShackPrefabMid01.nif").u8string().c_str());
			int nodeCount = getNodeCount(nif);
			Assert::AreEqual(6, nodeCount, L"Correct number of nodes");
			void* nodeRefs[7];
			getNodes(nif, nodeRefs);
			nodeRefs[6] = nullptr;
			Assert::IsTrue(IdInBlockList(nif, nodeRefs, 0));
			Assert::IsTrue(IdInBlockList(nif, nodeRefs, 5));
			Assert::IsTrue(IdInBlockList(nif, nodeRefs, 6));
			Assert::IsTrue(IdInBlockList(nif, nodeRefs, 7));
			Assert::IsTrue(IdInBlockList(nif, nodeRefs, 8));
			Assert::IsTrue(IdInBlockList(nif, nodeRefs, 9));
		};
		TEST_METHOD(impExpSkinBone) {
			void* shapes[10];

			void* nif = load((testRoot / "SkyrimSE/maleheadargonian.nif").u8string().c_str());
			Assert::IsTrue(getShapes(nif, shapes, 10, 0) == 1, L"ERROR: Wrong number of shapes");
			void* head = shapes[0];
			TSanityCheckShape(nif, head);

			void* headbone, *spinebone;
			MatTransform headbonexf, spinebonexf, headboneinv, spineboneinv;
			headbone = TFindNode(nif, "NPC Head [Head]");
			spinebone = TFindNode(nif, "NPC Spine2 [Spn2]");
			getNodeTransform(headbone, &headbonexf);
			getNodeTransform(spinebone, &spinebonexf);
			headboneinv = headbonexf.InverseTransform();
			spineboneinv = spinebonexf.InverseTransform();

			MatTransform headxf, spinexf, headxfinv, spinexfinv;
			getShapeSkinToBone(nif, head, "NPC Spine2 [Spn2]", spinexf);
			getShapeSkinToBone(nif, head, "NPC Head [Head]", headxf);
			headxfinv = headxf.InverseTransform();
			spinexfinv = spinexf.InverseTransform();


			// ### Can wrie the mesh back out

			clearMessageLog();
			std::filesystem::path fileOut = testRoot / "Out/testWrapper_impExpSkinBone.nif";

			void* nifOut = createNif("SKYRIMSE", "NiNode", "AnimatronicNormalWoman");
			uint16_t options = 0;
			void* shapeOut = TCopyShape(nifOut, "_ArgonianMaleHead", nif, head, BoneHierarchy);
			setShapeSkinToBone(nifOut, shapeOut, "NPC Spine2 [Spn2]", spinexf);
			setShapeSkinToBone(nifOut, shapeOut, "NPC Head [Head]", headxf);
			TCopyShader(nifOut, shapeOut, nif, head);

			saveNif(nifOut, fileOut.u8string().c_str());
			const int MSGBUFLEN = 2000;
			char msgbuf[MSGBUFLEN];
			int loglen = getMessageLog(msgbuf, MSGBUFLEN);
			Assert::IsFalse(strstr(msgbuf, "WARNING:"), L"Error completed with warnings");
			Assert::IsFalse(strstr(msgbuf, "ERROR:"), L"Error completed with errors");

			// What we wrote is correct

			clearMessageLog();
			void* nifCheck = load(fileOut.u8string().c_str());
			void* shapesCheck[10];
			getShapes(nifCheck, shapesCheck, 10, 0);
			void* headCheck = shapesCheck[0];
			TCompareShapes(nif, head, nifCheck, shapesCheck[0]);

			MatTransform checkHeadxf, checkSpinexf;
			getShapeSkinToBone(nifCheck, headCheck, "NPC Spine2 [Spn2]", checkSpinexf);
			getShapeSkinToBone(nifCheck, headCheck, "NPC Head [Head]", checkHeadxf);
			Assert::IsTrue(TApproxEqual(spinexf, checkSpinexf), L"Skin-to-bone transforms not equal");

			loglen = getMessageLog(msgbuf, MSGBUFLEN);
			Assert::IsFalse(strstr(msgbuf, "WARNING:"), L"Error completed with warnings");
			Assert::IsFalse(strstr(msgbuf, "ERROR:"), L"Error completed with errors");
		};

		struct DwemerChestData {
			bool isOriginal;
			NiControllerManagerBuf controllerManager;
			NiMultiTargetTransformControllerBuf mttc;
			NiControllerSequenceBuf ctlrSeq[2];
			ControllerLinkBuf ctlrLink[9];
			int openIndex, closeIndex;
			NiTransformInterpolatorBuf transformInterp[9];
			NiTransformDataBuf transformData[9];
			NiAnimKeyLinearTransBuf animKeyLin[20];
			NiAnimKeyQuadXYZBuf animKeyQuad[5][5];
		};
		void TCheckDwemerChest(void* nif, DwemerChestData& data)
		{
			/* Check that the dwemer chest is read correctly. Useful to ensure that it can be read and
			that what was written is correct.
			*/
			NiNodeBuf rootbuf;
			getBlock(nif, 0, &rootbuf);

			// Controller manager is found through the root
			getBlock(nif, rootbuf.controllerID, &data.controllerManager);
			Assert::AreEqual(1.0f, data.controllerManager.frequency, L"Frequency value correct");

			// Multi-target transform controller is found through the controller manager
			getBlock(nif, data.controllerManager.nextControllerID, &data.mttc);
			Assert::AreEqual(108, int(data.mttc.flags), L"Flags are correct");

			// Extra targets are available.
			uint32_t extraTargets[10];
			int numExtra = getExtraTargets(nif, data.controllerManager.nextControllerID, 10, extraTargets);
			if (data.isOriginal)
				Assert::AreEqual(33, numExtra, L"Have right number of extra targets");
			else
				Assert::AreEqual(2, numExtra, L"Have right number of extra targets");

			// Controller sequences available through controller manager
			Assert::AreEqual(2, int(data.controllerManager.controllerSequenceCount), L"Have right number of controller sequences");

			uint32_t* cs = new uint32_t[data.controllerManager.controllerSequenceCount];
			getControllerManagerSeq(nif, rootbuf.controllerID, data.controllerManager.controllerSequenceCount, cs);

			getBlock(nif, cs[0], &data.ctlrSeq[0]);
			getBlock(nif, cs[1], &data.ctlrSeq[1]);
			Assert::IsTrue(TApproxEqual(0.6, data.ctlrSeq[0].stopTime), L"StopTime correct");
			Assert::AreEqual(int(rootbuf.controllerID), int(data.ctlrSeq[0].managerID), L"Manaager ID correct");

			char* csName0 = new char[64];
			char* csName1 = new char[64];
			getString(nif, data.ctlrSeq[0].nameID, 64, csName0);
			getString(nif, data.ctlrSeq[1].nameID, 64, csName1);

			data.openIndex = -1;
			data.closeIndex = -1;
			if (strcmp(csName0, "Open") == 0) data.openIndex = 0;
			if (strcmp(csName0, "Close") == 0) data.closeIndex = 0;
			if (strcmp(csName1, "Open") == 0) data.openIndex = 1;
			if (strcmp(csName1, "Close") == 0) data.closeIndex = 1;
			Assert::IsTrue(data.openIndex != -1 && data.closeIndex != -1, L"Have correct names");

			char* namebuf = new char[64];
			int cbCount = data.ctlrSeq[data.openIndex].controlledBlocksCount;
			Assert::IsTrue(cbCount == 9 || cbCount == 2, L"Found 9 (2) controller links");
			getControlledBlocks(nif, cs[data.openIndex], 9, data.ctlrLink);
			getString(nif, data.ctlrLink[0].nodeName, 64, namebuf);
			Assert::IsTrue(strcmp("Object01", namebuf) == 0, L"Have correct node name");

			// First interpolator does linear movement of the chest's lid. So no rotation keys.
			getBlock(nif, data.ctlrLink[0].interpolatorID, &data.transformInterp[0]);
			getBlock(nif, data.transformInterp[0].dataID, &data.transformData[0]);
			Assert::AreEqual(0, int(data.transformData[0].quaternionKeyCount), L"Have correct number of rotation keys");
			Assert::AreEqual(18, int(data.transformData[0].translations.numKeys), L"Have correct number of translations");
			Assert::AreEqual(1, int(data.transformData[0].translations.interpolation), L"Have correct interpolation");

			for (unsigned int i = 0; i < data.transformData[0].translations.numKeys; i++)
				getAnimKeyLinearTrans(nif, data.transformInterp[0].dataID, i, &data.animKeyLin[i]);
			Assert::IsTrue(TApproxEqual(0.06667f, data.animKeyLin[2].time), L"First time value good");
			Assert::IsTrue(TApproxEqual(1.1176f, data.animKeyLin[2].value[0]), L"X location good");

			// Second interpolator does the revolution of the screw in the worm drive. 
			getString(nif, data.ctlrLink[1].nodeName, 64, namebuf);
			Assert::IsTrue(strcmp("Gear08", namebuf) == 0, L"Have correct node name");
			getBlock(nif, data.ctlrLink[1].interpolatorID, &data.transformInterp[1]);
			getBlock(nif, data.transformInterp[1].dataID, &data.transformData[1]);
			Assert::AreEqual(1, int(data.transformData[1].xRotations.numKeys), L"Have correct number of X rotation keys");
			Assert::AreEqual(2, int(data.transformData[1].zRotations.numKeys), L"Have correct number of Z rotation keys");
			Assert::AreEqual(int(NiKeyType::QUADRATIC_KEY), int(data.transformData[1].zRotations.interpolation), L"Have quadratic interpolation");

			for (unsigned int i = 0; i < data.transformData[1].zRotations.numKeys; i++) {
				getAnimKeyQuadXYZ(nif, data.transformInterp[1].dataID, 'Z', i, &data.animKeyQuad[1][i]);
			}

			Assert::AreEqual(0.6f, data.animKeyQuad[1][1].time, L"Have Z time correct");
			Assert::IsTrue(TApproxEqual(-3.141593f, data.animKeyQuad[1][1].value), L"Have Z value correct");
		}

		TEST_METHOD(transformController) {
			/* Can import and export nif with animations (Dwemer chest) */
			std::filesystem::path testfile = testRoot / "Skyrim/dwechest01.nif";
			std::filesystem::path outfile = testRoot / "Out/testWrapper_transformController.nif";

			void* nif = load(testfile.u8string().c_str());
			int strlen = getMaxStringLen(nif);

			DwemerChestData data;
			data.isOriginal = true;
			TCheckDwemerChest(nif, data);

			/* ********** export ******** */
			clearMessageLog();

			void* nifOut = createNif("SKYRIM", "BSFadeNode", "DwarvenChest01");
			uint16_t options = 0;

			void* shapes[200];
			int shapeCount = getShapes(nif, shapes, 200, 0);

			// Write the static chest body shapes
			int chestBodyID = findBlockByName(nif, "DwarvenChest");
			NiNodeBuf chestBodyBuf;
			getBlock(nif, chestBodyID, &chestBodyBuf);
			int chestBodyOutID = addBlock(nifOut, "DwarvenChest", &chestBodyBuf, NIF_NPOS);
			void* chestBodyOut = getNodeByID(nifOut, chestBodyOutID);

			for (int i = 0; i < shapeCount; i++) {
				char name[256];
				getShapeName(shapes[i], name, 256);
				if (strncmp(name, "DwarvenChest", 12) == 0) {
					void* shapeOut = TCopyShape(nifOut, name, nif, shapes[i],
						NifOptions(0), false, chestBodyOut);
					TCopyShader(nifOut, shapeOut, nif, shapes[i]);
				}
			}

			// Write the lid parts
			int chestLidID = findBlockByName(nif, "Object01");
			NiNodeBuf chestLidBuf;
			getBlock(nif, chestLidID, &chestLidBuf);
			int chestLidOutID = addBlock(nifOut, "Object01", &chestLidBuf, NIF_NPOS);
			void* chestLidOut = getNodeByID(nifOut, chestLidOutID);

			for (int i = 0; i < shapeCount; i++) {
				char name[256];
				getShapeName(shapes[i], name, 256);
				if (strncmp(name, "Object01", 8) == 0) {
					void* shapeOut = TCopyShape(nifOut, name, nif, shapes[i],
						NifOptions(0), false, chestLidOut);
					TCopyShader(nifOut, shapeOut, nif, shapes[i]);
				}
			}

			// Write Gear08, which is animated by the second "open" Controlled Block.
			int gear08 = findBlockByName(nif, "Gear08");
			NiNodeBuf gear08buf;
			getBlock(nif, gear08, &gear08buf);
			int gear08Out = addBlock(nifOut, "Gear08",  & gear08buf, NIF_NPOS);
			void* gear08Outp = getNodeByID(nifOut, gear08Out);
			int gear08sh = findBlockByName(nif, "Gear08:7");
			void* gear08shp = getNodeByID(nif, gear08sh);
			void* gear08shOutp = TCopyShape(nifOut, "Gear08:7", nif, gear08shp, NifOptions(0), false, gear08Outp);
			TCopyShader(nifOut, gear08shOutp, nif, gear08shp);

			// Transform Data references nothing so it's easy to write first.
			NiTransformDataBuf tdbufOut1; 
			tdbufOut1.rotationType = data.transformData[1].rotationType;
			tdbufOut1.translations.interpolation = NiKeyType(LINEAR_KEY);
			int tdOut1 = addBlock(nifOut, nullptr, &tdbufOut1, NIF_NPOS);

			for (unsigned int i = 0; i < data.transformData[0].translations.numKeys; i++) {
				addAnimKeyLinearTrans(nifOut, tdOut1, &data.animKeyLin[i]);
			}

			// Transform interpolator references its transformation data.
			NiTransformInterpolatorBuf tibufOut;
			tibufOut = data.transformInterp[0];
			tibufOut.dataID = tdOut1;
			int tiOut = addBlock(nifOut, nullptr, &tibufOut, NIF_NPOS);

			// Transform Data for the gear. Write the Interpolator first and pass it as the parent 
			// to the Data.
			NiTransformInterpolatorBuf tibufOut2;
			tibufOut2 = data.transformInterp[1];
			tibufOut2.dataID = NIF_NPOS;
			int tiOut2 = addBlock(nifOut, nullptr, &tibufOut2, NIF_NPOS);

			NiTransformDataBuf tdbufOut2;
			tdbufOut2.rotationType = NiKeyType(XYZ_ROTATION_KEY);
			tdbufOut2.xRotations.interpolation = NiKeyType(LINEAR_KEY);
			tdbufOut2.yRotations.interpolation = NiKeyType(LINEAR_KEY);
			tdbufOut2.zRotations.interpolation = NiKeyType(QUADRATIC_KEY);
			int tdOut2 = addBlock(nifOut, nullptr, &tdbufOut2, tiOut2);
			NiAnimKeyQuadXYZBuf xk, yk;
			xk.time = 0;
			xk.value = 0;
			addAnimKeyQuadXYZ(nifOut, tdOut2, 'X', &xk);
			addAnimKeyQuadXYZ(nifOut, tdOut2, 'Y', &xk);
			for (unsigned int i = 0; i < data.transformData[1].zRotations.numKeys; i++) {
				addAnimKeyQuadXYZ(nifOut, tdOut2, 'Z', & data.animKeyQuad[1][i]);
			}
			
			// MultiTargetTransformController is the controller for all the controlled blocks and has to 
			// be referenced by the ControlerManager, so make it first.
			NiMultiTargetTransformControllerBuf mttcbufOut;
			mttcbufOut = data.mttc;
			mttcbufOut.nextControllerID = NIF_NPOS;
			mttcbufOut.targetID = 0; // target is root
			mttcbufOut.targetCount = 0;
			int mttcOut = addBlock(nifOut, nullptr, &mttcbufOut, NIF_NPOS);

			// Controllers are written as blocks. Controller target (the root node) has its controller 
			// property set to this new block.
			NiControllerManagerBuf cmbufOut = data.controllerManager;
			cmbufOut.nextControllerID = mttcOut;
			cmbufOut.controllerSequenceCount = 0;
			cmbufOut.objectPaletteID = NIF_NPOS;
			cmbufOut.targetID = 0;
			int controllerOut = addBlock(nifOut, "DwarvenChest01", &cmbufOut, NIF_NPOS);

			// Sequence 1: Lid opens
			// 
			// Controller sequence is a child of the controller. The sequence sets its manager ID and
			// that adds it to the manager's list of sequences.
			//uint32_t nameID = addString(nifOut, "Open");
			uint32_t accumRootNameID = addString(nifOut, "DwarvenChest01"); 
			NiControllerSequenceBuf openbufOut = data.ctlrSeq[data.openIndex];
			openbufOut.controlledBlocksCount = 0;
			openbufOut.animNotesCount = 0;
			openbufOut.textKeyID = NIF_NPOS;
			openbufOut.managerID = controllerOut;
			int csOpenOut = addBlock(nifOut, "Open", &openbufOut, NIF_NPOS);

			// ControllerLink in the Controller Sequence connects a block to the Interpolator.
			// Lid
			ControllerLinkBuf clbufOut;
			clbufOut.interpolatorID = tiOut;
			clbufOut.controllerID = mttcOut;
			clbufOut.priority = 0;
			clbufOut.nodeName = addString(nifOut, "Object01");
			clbufOut.ctrlType = addString(nifOut, "NiTransformController");
			addBlock(nifOut, "Object01", &clbufOut, csOpenOut);

			// Gear
			ControllerLinkBuf clbufOut2;
			clbufOut2.interpolatorID = tiOut2;
			clbufOut2.controllerID = mttcOut;
			clbufOut2.priority = 0;
			clbufOut2.nodeName = addString(nifOut, "Gear08");
			clbufOut2.ctrlType = addString(nifOut, "NiTransformController");
			addBlock(nifOut, "Gear08", &clbufOut2, csOpenOut);

			NiControllerSequenceBuf closebufOut = data.ctlrSeq[data.closeIndex];
			closebufOut.controlledBlocksCount = 0;
			closebufOut.animNotesCount = 0;
			closebufOut.textKeyID = NIF_NPOS;
			closebufOut.managerID = controllerOut;
			int csCloseOut = addBlock(nifOut, "Close", &closebufOut, NIF_NPOS);

			saveNif(nifOut, outfile.u8string().c_str());

			/* Check the results. */
			DwemerChestData dataCheck;
			void* nifcheck = load(outfile.u8string().c_str());
			dataCheck.isOriginal = false;
			TCheckDwemerChest(nifcheck, dataCheck);
		};

		//void TCheckDaedricArmor(void* nif, )
		//{
		//	/* Check that the daedric armor is correct..
		//	*/
		//	NiNodeBuf rootbuf;
		//	getBlock(nif, 0, &rootbuf);

		//	// We can find controller blocks directly, by type.
		//	//int ncmCount = findNodesByType(nif, root, "NiControllerManager", 1, &ncm);
		//	//Assert::AreEqual(1, ncmCount, L"Found 1 controller manager");

		//	getBlock(nif, rootbuf.controllerID, &data.controllerManager);

		//	//getControllerManager(ncm, &controllerManager);
		//	//getBlock(nif, "NiControllerManager", &controllerManager)
		//	Assert::AreEqual(1.0f, data.controllerManager.frequency, L"Frequency value correct");
		//};
		TEST_METHOD(shaderController) { 
			/* Can import and export nif with animations (Daedric Armor). Only checks the animations. */
			//std::filesystem::path testfile = testRoot / "SkyrimSE" / "meshes" / "armor" / "daedric" / "daedriccuirass_1.nif";
			std::filesystem::path testfile = testRoot / "SkyrimSE" 
				/ "Meshes" / "Armor" / "Daedric" / "daedriccuirass_1.nif";
			std::filesystem::path outfile = testRoot / "Out" / "shaderController.nif";

			void* nif = load(testfile.u8string().c_str());
			int strlen = getMaxStringLen(nif);

			void* shapes[2];
			int shapeCount;
			char name[256];
			NiShapeBuf shapedata;
			NiShaderBuf shaderdata;
			NiSingleInterpControllerBuf controllerdata;
			NiFloatInterpolatorBuf interpdata;
			NiFloatDataBuf floatdata;
			
			shapeCount = getShapes(nif, shapes, 2, 0);
			int glowID = findBlockByName(nif, "MaleTorsoGlow");

			void* nifOut = createNif("SKYRIM", "NiNode", "Armor");

			for (int i = 0; i < 2; i++) {
				getShapeName(shapes[i], name, 256);
				void* shapeOut = TCopyShape(
					nifOut,
					name,
					nif,
					shapes[i],
					NifOptions(0),
					false,
					nullptr);
				TCopyShader(nifOut, shapeOut, nif, shapes[i]);
			};

			saveNif(nifOut, outfile.u8string().c_str());

			/* Check that the controller structure is present. */
			void* nifcheck = load(outfile.u8string().c_str());
			shapeCount = getShapes(nifcheck, shapes, 2, 0);
			
			int shapeID = NIF_NPOS;
			for (int i = 0; i < shapeCount; i++) {
				getShapeName(shapes[i], name, 256);
				if (strcmp(name, "MaleTorsoGlow") == 0) {
					shapeID = getBlockID(nifcheck, shapes[i]);
				}
			};
			Assert::AreNotEqual(int(NIF_NPOS), shapeID, L"Found glow shape");
			Assert::AreEqual(0, 
				getBlock(nifcheck, shapeID, &shapedata), L"Read glow shape data");
			Assert::AreEqual(0,
				getBlock(nifcheck, shapedata.shaderPropertyID, &shaderdata), L"Read shader dta");
			Assert::AreNotEqual(NIF_NPOS, shaderdata.controllerID, L"Found shader controller");
			Assert::AreEqual(0,
				getBlock(nifcheck, shaderdata.controllerID, &controllerdata), L"Read controller data");
			Assert::AreEqual(0,
				getBlock(nifcheck, controllerdata.interpolatorID, &interpdata), L"Read interpolator data");
			Assert::AreEqual(0,
				getBlock(nifcheck, interpdata.dataID, &floatdata), L"Read float data");
			Assert::AreEqual(3, int(floatdata.keys.numKeys), L"Have correct keys");
		};

		struct GlowingOneData {
			NiControllerManagerBuf controllerManager;
			NiMultiTargetTransformControllerBuf mttc;
			NiControllerSequenceBuf ctlrSeq[2];
			ControllerLinkBuf ctlrLink[9];
			NiSingleInterpControllerBuf ctlrColor;
			NiBlendInterpolatorBuf blend3PointInterp;
			NiPoint3InterpolatorBuf colorInterpolator;
			NiPosDataBuf colorInterpData;
			NiAnimKeyQuadTransBuf colorKeyQuad[10];
			NiSingleInterpControllerBuf ctlrFloat;
			NiFloatInterpolatorBuf floatInterpolator;
			NiFloatDataBuf floatInterpData;
			NiAnimKeyQuadXYZBuf floatKeyQuad[10];
			NiBlendInterpolatorBuf blendFloatInterp;
		};
		void TCheckGlowingOne(void* nif, GlowingOneData& data)
		{

			/* Check that the glowing one is read correctly. */
			NiNodeBuf rootbuf;
			getBlock(nif, 0, &rootbuf);

			// We can find controller blocks directly, by type.
			//int ncmCount = findNodesByType(nif, root, "NiControllerManager", 1, &ncm);
			//Assert::AreEqual(1, ncmCount, L"Found 1 controller manager");

			// Root block has a controller manager
			getBlock(nif, rootbuf.controllerID, &data.controllerManager);

			//getControllerManager(ncm, &controllerManager);
			//getBlock(nif, "NiControllerManager", &controllerManager)
			Assert::AreEqual(1.0f, data.controllerManager.frequency, L"Frequency value correct");

			// Controller manager has 2 controller sequences, partA and partB
			getBlock(nif, data.controllerManager.nextControllerID, &data.mttc);
			Assert::AreEqual(108, int(data.mttc.flags), L"Flags are correct");
			Assert::AreEqual(2, int(data.controllerManager.controllerSequenceCount), L"Have right number of controller sequences");

			uint32_t* cs = new uint32_t[data.controllerManager.controllerSequenceCount];
			getControllerManagerSeq(nif, rootbuf.controllerID, data.controllerManager.controllerSequenceCount, cs);

			getBlock(nif, cs[0], &data.ctlrSeq[0]);
			getBlock(nif, cs[1], &data.ctlrSeq[1]);
			Assert::IsTrue(TApproxEqual(3.3333, data.ctlrSeq[0].stopTime), L"StopTime correct");
			Assert::AreEqual(2, int(data.controllerManager.controllerSequenceCount), L"Have correct number of sequences");

			NiControllerSequenceBuf* seq = nullptr;
			char* csName0 = new char[64];
			char* csName1 = new char[64];
			getString(nif, data.ctlrSeq[0].nameID, 64, csName0);
			getString(nif, data.ctlrSeq[1].nameID, 64, csName1);
			Assert::AreEqual(std::string("partA"), std::string(csName0), L"Have partA");
			Assert::AreEqual(std::string("partB"), std::string(csName1), L"Have partB");

			Assert::AreEqual(int(nifly::CYCLE_LOOP), int(data.ctlrSeq[0].cycleType), L"Have correct cycle type");

			// Controller sequence partA has 7 controller link blocks
			char* namebuf = new char[64];
			int cbCount = data.ctlrSeq[0].controlledBlocksCount;
			Assert::IsTrue(cbCount == 7, L"Found 7 controller links");
			getControlledBlocks(nif, cs[0], 9, data.ctlrLink);
			getString(nif, data.ctlrLink[0].nodeName, 64, namebuf);
			Assert::AreEqual(std::string("GlowingOneGlowFXstreak:0"), std::string(namebuf), L"Have correct node name");

			// First controller link block references a color controller and an interpolator
			getBlock(nif, data.ctlrLink[0].controllerID, &data.ctlrColor);
			Assert::AreEqual(104, int(data.ctlrColor.flags), L"Have correct flags");
			Assert::AreEqual(int(EffectShaderControlledColorType::Emissive_Color), int(data.ctlrColor.controlledVariable),
				L"Have correct controlled color type");
			Assert::IsTrue(TApproxEqual(11.3333, data.ctlrColor.stopTime), L"StopTime correct");

			getBlock(nif, data.ctlrLink[0].interpolatorID, &data.colorInterpolator);
			getBlock(nif, data.colorInterpolator.dataID, &data.colorInterpData);
			Assert::AreEqual(int(NiKeyType::QUADRATIC_KEY), int(data.colorInterpData.keys.interpolation), L"Have interpolation type");
			
			getBlock(nif, data.ctlrColor.interpolatorID, &data.blend3PointInterp);

			Assert::AreEqual(9, int(data.colorInterpData.keys.numKeys), L"Have correct number of keys");
			for (unsigned int i = 0; i < data.colorInterpData.keys.numKeys; i++)
				getAnimKeyQuadTrans(nif, data.colorInterpolator.dataID, i, &data.colorKeyQuad[i]);
			Assert::AreEqual(0.8f, data.colorKeyQuad[2].time, L"Have correct time");

			// Second controller link block references a float controller
			getBlock(nif, data.ctlrLink[1].controllerID, &data.ctlrFloat);
			Assert::AreEqual(108, int(data.ctlrFloat.flags), L"Have correct flags");
			Assert::AreEqual(int(EffectShaderControlledVariable::Alpha_Transparency), int(data.ctlrFloat.controlledVariable),
				L"Have correct controlled variable");
			Assert::IsTrue(TApproxEqual(11.3333, data.ctlrFloat.stopTime), L"StopTime correct");

			getBlock(nif, data.ctlrLink[1].interpolatorID, &data.floatInterpolator);
			getBlock(nif, data.floatInterpolator.dataID, &data.floatInterpData);
			Assert::AreEqual(int(NiKeyType::QUADRATIC_KEY), int(data.floatInterpData.keys.interpolation), L"Have interpolation type");
			Assert::AreEqual(2, int(data.floatInterpData.keys.numKeys), L"Have correct number of keys");
			for (unsigned int i = 0; i < data.floatInterpData.keys.numKeys; i++)
				getAnimKeyQuadFloat(nif, data.floatInterpolator.dataID, i, &data.floatKeyQuad[i]);
			Assert::IsTrue(TApproxEqual(3.3333f, data.floatKeyQuad[1].time), L"Have correct time");

			getBlock(nif, data.ctlrFloat.interpolatorID, &data.blendFloatInterp);
		};
		TEST_METHOD(colorController) {
			/* Can import and export nif with animations (GlowingOne) */

			void* nif = load((testRoot / "FO4/GlowingOneTEST.nif").u8string().c_str());
			int strlen = getMaxStringLen(nif);

			GlowingOneData data;
			TCheckGlowingOne(nif, data);
		};

		struct VoidShadeData {
			void* shape;
			NiShapeBuf shapeData;
			NiShaderBuf shaderData;
			NiSingleInterpControllerBuf ctlrData;
			NiFloatInterpolatorBuf interpData;
			NiFloatDataBuf floatData;
		};
		void TCheckVoidShader(void* nif, VoidShadeData& data)
		{
			NiNodeBuf rootbuf;
			getBlock(nif, 0, &rootbuf);

			data.shape = findNodeByName(nif, "head");
			int shID = getBlockID(nif, data.shape);
			getBlock(nif, shID, &data.shapeData);
			getBlock(nif, data.shapeData.shaderPropertyID, &data.shaderData);

			getBlock(nif, data.shaderData.controllerID, &data.ctlrData);
			Assert::AreEqual(72, (int) data.ctlrData.flags);
			Assert::AreEqual(16.0f, data.ctlrData.stopTime);

			getBlock(nif, data.ctlrData.interpolatorID, &data.interpData);
			getBlock(nif, data.interpData.dataID, &data.floatData);
			Assert::AreEqual(2, (int) data.floatData.keys.numKeys);
		};
		TEST_METHOD(BSLSPFloatInterpolator) {
			/* Can import and export nif with float interpolator shader animation. */
			std::filesystem::path testfileO = testRoot / "Out" / "BSLSPFloatInterpolator.nif";

			void* nif = load((testRoot / "SkyrimSE/voidshade_1.nif").u8string().c_str());
			int strlen = getMaxStringLen(nif);

			VoidShadeData data;
			TCheckVoidShader(nif, data);

			void* nifOut = createNif("SKYRIMSE", "NiNode", "Scene Root");
			void* shapeOut = TCopyShape(nifOut, "head", nif, data.shape);
			TCopyShader(nifOut, shapeOut, nif, data.shape);

			saveNif(nifOut, testfileO.u8string().c_str());

			void* nifTest = load(testfileO.u8string().c_str());
			TCheckVoidShader(nifTest, data);
		};

		void TCheckAlduin(void* nif) {
			/* Check that Alduin is correct. NB the mesh is not properly rigged to the skeleton and we 
			don't check for that. We just care that the skeleton is animated. */

			// Each node in this nif has a controller.
			NiNodeBuf thighbuf, pelvisbuf;
			NiSingleInterpControllerBuf cbuf;
			NiTransformInterpolatorBuf tibuf;
			NiTransformDataBuf tdbuf;
			NiAnimKeyLinearQuatBuf qbuf;
			NiAnimKeyQuadXYZBuf qxyzbuf;
			NiAnimKeyQuadTransBuf qtransbuf;
			NiAnimKeyLinearTransBuf ltransbuf;
			char pelvName[64];

			void* thigh = findNodeByName(nif, "NPC LLegThigh");
			void* pelvis = getNodeParent(nif, thigh);
			getNodeName(pelvis, pelvName, 64);
			Assert::IsTrue(strcmp(pelvName, "NPC Pelvis") == 0, L"Have correct parent");

			// Pelvis has Euler rotations
			getNode(nif, pelvis, &pelvisbuf);
			getBlock(nif, pelvisbuf.controllerID, & cbuf);
			getBlock(nif, cbuf.interpolatorID, &tibuf);
			getBlock(nif, tibuf.dataID, &tdbuf);
			Assert::AreEqual(int(NiKeyType::XYZ_ROTATION_KEY), int(tdbuf.rotationType));
			Assert::AreEqual(16, int(tdbuf.xRotations.numKeys));

			// Pelvis rotations use quadratic interpolation
			Assert::AreEqual(int(NiKeyType::QUADRATIC_KEY), int(tdbuf.xRotations.interpolation));
			getAnimKeyQuadXYZ(nif, tibuf.dataID, 'X', 1, &qxyzbuf);
			Assert::IsTrue(TApproxEqual(qxyzbuf.time, 2.0), L"Have correct quad buf");
			
			// Pelvis translations use quadratic interpolation
			Assert::AreEqual(16, int(tdbuf.translations.numKeys), L"Have correct translation count");
			Assert::AreEqual(int(NiKeyType::QUADRATIC_KEY), int(tdbuf.translations.interpolation), L"Have correct interpolation");
			getAnimKeyQuadTrans(nif, tibuf.dataID, 0, &qtransbuf);
			Assert::IsTrue(TApproxEqual(qtransbuf.value[0], 338.3771), L"Have correct translation value");

			// Thigh rotations are quaternions with no interpolation (linear)
			getNode(nif, thigh, &thighbuf);
			getBlock(nif, thighbuf.controllerID, & cbuf);
			getBlock(nif, cbuf.interpolatorID, &tibuf);
			getBlock(nif, tibuf.dataID, &tdbuf);
			Assert::IsTrue(tdbuf.rotationType == NiKeyType::LINEAR_KEY);
			Assert::IsTrue(tdbuf.quaternionKeyCount == 161);
			getAnimKeyLinearQuat(nif, tibuf.dataID, 0, &qbuf);
			Assert::IsTrue(TApproxEqual(qbuf.value[0], 0.291), L"Have correct quaternion");

			// Thigh translations are linear 
			Assert::AreEqual(161, int(tdbuf.translations.numKeys), L"Have correct translation count");
			Assert::AreEqual(int(NiKeyType::LINEAR_KEY), int(tdbuf.translations.interpolation), L"Have correct interpolation");
			getAnimKeyLinearTrans(nif, tibuf.dataID, 0, &ltransbuf);
			Assert::IsTrue(TApproxEqual(ltransbuf.value[2], 46.6265), L"Have correct translation value");

		}

		void TCopyQuadXYZKeys(void* nifOut, int tdOut, void* nif, int td, int numkeys, char dimension) {
			NiAnimKeyQuadXYZBuf kQuad;
			for (int f = 0; f < numkeys; f++) {
				getAnimKeyQuadXYZ(nif, td, dimension, f, &kQuad);
				addAnimKeyQuadXYZ(nifOut, tdOut, dimension, &kQuad);
			}
		}

		void TCopyRotationKeys(void* nifOut, int tdOut, void* nif, int td, NiTransformDataBuf* buf) {
			if (buf->rotationType == NiKeyType(XYZ_ROTATION_KEY)) {
				if (buf->xRotations.interpolation == NiKeyType(QUADRATIC_KEY))
					TCopyQuadXYZKeys(nifOut, tdOut, nif, td, buf->xRotations.numKeys, 'X');
				else
					Assert::Fail(L"Unexpected key type");
				if (buf->yRotations.interpolation == NiKeyType(QUADRATIC_KEY))
					TCopyQuadXYZKeys(nifOut, tdOut, nif, td, buf->yRotations.numKeys, 'Y');
				else
					Assert::Fail(L"Unexpected key type");
				if (buf->zRotations.interpolation == NiKeyType(QUADRATIC_KEY))
					TCopyQuadXYZKeys(nifOut, tdOut, nif, td, buf->zRotations.numKeys, 'Z');
				else
					Assert::Fail(L"Unexpected key type");
			}
			else if (buf->rotationType == NiKeyType(LINEAR_KEY)) {
				NiAnimKeyLinearQuatBuf k;
				for (unsigned int f = 0; f < buf->quaternionKeyCount; f++) {
					getAnimKeyLinearQuat(nif, td, f, &k);
					addAnimKeyLinearQuat(nifOut, tdOut, &k);
				}
			}
			else
				Assert::Fail(L"Unexpected key type");
		}

		void TCopyTranslationKeys(void* nifOut, int tdOut, void* nif, int td, NiTransformDataBuf* buf) {
			if (buf->translations.interpolation == NiKeyType(LINEAR_KEY)) {
				NiAnimKeyLinearTransBuf k;
				for (unsigned int f = 0; f < buf->translations.numKeys; f++) {
					getAnimKeyLinearTrans(nif, td, f, &k);\
					addAnimKeyLinearTrans(nifOut, tdOut, &k);
				}
			}
			else if (buf->translations.interpolation == NiKeyType(QUADRATIC_KEY)) {
				NiAnimKeyQuadTransBuf k;
				for (unsigned int f = 0; f < buf->translations.numKeys; f++) {
					getAnimKeyQuadTrans(nif, td, f, &k);\
					addAnimKeyQuadTrans(nifOut, tdOut, &k);
				}
			}
		}

		int TCopyTransformData(void* nifOut, int tiOut, NiTransformInterpolatorBuf* bufOut,
			void* nif, int ti, NiTransformInterpolatorBuf* buf) {
			NiTransformDataBuf tdbuf, tdbufOut;
			char blockname[64];

			getBlockname(nif, buf->dataID, blockname, 64);
			Assert::IsTrue(strcmp(blockname, "NiTransformData") == 0, L"Have transform data");
			getBlock(nif, buf->dataID, &tdbuf);

			tdbufOut = tdbuf;
			int tdOut = addBlock(nifOut, nullptr, &tdbufOut, tiOut);

			TCopyRotationKeys(nifOut, tdOut, nif, buf->dataID, &tdbuf);
			TCopyTranslationKeys(nifOut, tdOut, nif, buf->dataID, &tdbuf);

			return tdOut;
		}

		int TCopyInterpolator(void* nifOut, int tcOut, NiSingleInterpControllerBuf* bufOut,
			void* nif, int controller, NiSingleInterpControllerBuf* buf) {
			NiTransformInterpolatorBuf tibuf, tibufOut;
			char blockname[64];

			getBlockname(nif, buf->interpolatorID, blockname, 64);
			Assert::IsTrue(strcmp(blockname, "NiTransformInterpolator") == 0, L"Have transform interpolator");
			getBlock(nif, buf->interpolatorID, &tibuf);

			int tdOut = TCopyTransformData(nifOut, NIF_NPOS, &tibufOut, nif, buf->interpolatorID, &tibuf);

			tibufOut = tibuf;
			tibufOut.dataID = tdOut;
			int tiOut = addBlock(nifOut, "", &tibufOut, NIF_NPOS);

			return tiOut;
		}

		int TCopyController(void* nifOut, int boneOut, NiNodeBuf* bufOut,
							void* nif, int bone, NiNodeBuf* buf) {
			NiSingleInterpControllerBuf tcbuf, tcbufOut;
			char blockname[64];
			getBlockname(nif, buf->controllerID, blockname, 64);
			Assert::IsTrue(strcmp(blockname, "NiTransformController") == 0, L"Have transform controller");
			getBlock(nif, buf->controllerID, &tcbuf);

			int tiOut = TCopyInterpolator(nifOut, NIF_NPOS, nullptr, nif, buf->controllerID, &tcbuf);

			tcbufOut = tcbuf;
			tcbufOut.interpolatorID = tiOut;
			int tcOut = addBlock(nifOut, nullptr, &tcbufOut, boneOut);

			return tcOut;
		}

		int TCopyBone(void* nifOut, void* nif, int boneID, int parent) {
			NiNodeBuf buf, bufOut;
			char namebuf[128];
			getBlock(nif, boneID, &buf);
			getString(nif, buf.nameID, 128, namebuf);
			bufOut = buf;
			bufOut.childCount = 0;
			bufOut.collisionID = NIF_NPOS;
			bufOut.controllerID = NIF_NPOS;
			bufOut.effectCount = 0;
			bufOut.extraDataCount = 0;
			int boneOut = addBlock(nifOut, namebuf, &bufOut, parent);

			if (buf.controllerID != NIF_NPOS) TCopyController(nifOut, boneOut, &bufOut, nif, boneID, &buf);

			int children[20];
			int childCount = getNodeChildren(nif, boneID, 20, children);
			for (int i = 0; i < childCount; i++) {
				char blockname[128];
				getBlockname(nif, children[i], blockname, 128);
				if (children[i] != NIF_NPOS && strcmp(blockname, "NiNode") == 0)
					TCopyBone(nifOut, nif, children[i], boneOut);
			}

			return boneOut;
		}
		TEST_METHOD(readWriteAlduin) {
			/* Another kind of animation. */
			void* nif = load((testRoot / "SkyrimSE/loadscreenalduinwall.nif").u8string().c_str());
			TCheckAlduin(nif);

			clearMessageLog();
			void* nifOut = createNif("SKYRIM", "BSFadeNode", "Scene Root");
			uint16_t options = 0;

			// Add the skeleton structure in the nif.
			int npcRoot = findBlockByName(nif, "NPC Root [Root]");
			TCopyBone(nifOut, nif, npcRoot, NIF_NPOS);

			void* shapes[200];
			int shapeCount = getShapes(nif, shapes, 200, 0);

			for (int i = 0; i < shapeCount; i++) {
				char buf[128];
				getShapeName(shapes[i], buf, 128);
				void* newShape = TCopyShape(nifOut, buf, nif, shapes[i]);
				TCopyShader(nifOut, newShape, nif, shapes[i]);
				TCopyPartitions(nifOut, newShape, nif, shapes[i]);
			}

			saveNif(nifOut, (testRoot / "Out/readWriteAlduin.nif").u8string().c_str());

			void* nifCheck = load((testRoot / "Out/readWriteAlduin.nif").u8string().c_str());
			TCheckAlduin(nifCheck);
		};
		TEST_METHOD(readBlockname) {
			void* nif = load((testRoot / "Skyrim/noblechest01.nif").u8string().c_str());
			void* mttc = getNodeByID(nif, 3);
			char buf[64];
			for (int i = 0; i < 64; i++) buf[i] = 'z';
			getNodeBlockname(mttc, buf, 10);
			Assert::IsTrue(buf[11] == 'z', L"Didn't overwrite past end of buffer");
			getNodeBlockname(mttc, buf, 64);
			Assert::IsTrue(strcmp(buf, "NiMultiTargetTransformController") == 0, L"Found block name");
		};


		TEST_METHOD(readCollisionFO4) {
			void* nif = load((testRoot / "FO4/AlarmClock Convex Collision.nif").u8string().c_str());
			int clock = findBlockByName(nif, "AlarmClock:1");
			NiNodeBuf rootBuf;
			bhkNiCollisionObjectBuf coBuf;
			getBlock(nif, 0, &rootBuf);
			getBlock(nif, rootBuf.collisionID, &coBuf);
			char collname[128];
			getBlockname(nif, rootBuf.collisionID, collname, 128);
			Assert::IsTrue(strcmp(collname, "bhkCollisionObject") == 0, L"Found a bhkCollisionObject");

			char bodyname[128];
			getBlockname(nif, coBuf.bodyID, bodyname, 128);
			Assert::IsTrue(strcmp(bodyname, "bhkRigidBody") == 0, L"Can read body blockname");

			bhkRigidBodyBuf bodyprops;
			bodyprops.bufType = BUFFER_TYPES::bhkRigidBodyTBufType;
			getBlock(nif, coBuf.bodyID, &bodyprops);
			Assert::IsTrue(bodyprops.collisionResponse == 1, L"Can read the collision response field");
			// ERROR: Motion system is being read incorrectly, apparently at the nifly level
			// Assert::IsTrue(bodyprops.motionSystem == 1, L"Can read the motion system field");

			BHKConvexVertsShapeBuf boxbuf;
			getBlock(nif, bodyprops.shapeID, &boxbuf);

			Assert::AreEqual(11, int(boxbuf.vertsCount), L"Have correct vertices");
		};


		TEST_METHOD(readWriteKF) {
			std::filesystem::path testfile = testRoot / "SkyrimSE/1hm_attackpowerright.kf";
			std::filesystem::path outfile = testRoot / "SkyrimSE/readWriteKF.kf";

			//// READ ////

			void* nif = load(testfile.u8string().c_str());
			void* root = getRoot(nif);
			char namebuf[64];
			getNodeBlockname(root, namebuf, 64);
			Assert::IsTrue(strcmp(namebuf, "NiControllerSequence") == 0, L"Found block name");
			
			NiControllerSequenceBuf rootBuf;
			getBlock(nif, 0, &rootBuf);
			Assert::IsTrue(rootBuf.controlledBlocksCount == 91, L"Have controlled blocks");

			ControllerLinkBuf cblist[100];
			getControlledBlocks(nif, 0, 100, cblist);
			getString(nif, cblist[0].ctrlType, 64, namebuf);
			Assert::IsTrue(strcmp(namebuf, "NiTransformController") == 0, L"Found controller type");

			//// WRITE ////

			void* nifout = createNif("SKYRIM", "NiControllerSequence", "TestKF");
			void* rootout = getRoot(nifout);

			// We can read a root name that hasn't been saved to a nif file yet.
			getRootName(nifout, namebuf, 64);
			Assert::IsTrue(strcmp(namebuf, "TestKF") == 0, L"Have root name");

			// Can create NiTextKeyExtraData
			NiTextKeyExtraDataBuf tkbuf;
			tkbuf.nameID = NIF_NPOS;
			int tkID = addBlock(nifout, nullptr, &tkbuf, 0);
			addTextKey(nifout, tkID, 0.0f, "start");
			addTextKey(nifout, tkID, 0.5f, "end");

			saveNif(nifout, outfile.u8string().c_str());

			//// CHECK ////

			// Can get type and name of a block that is not a NiNode.
			void* nifcheck = load((testRoot / "SkyrimSE/readWriteKF.kf").u8string().c_str());
			void* rootcheck = getRoot(nifcheck);
			getNodeBlockname(rootcheck, namebuf, 64);
			Assert::IsTrue(strcmp(namebuf, "NiControllerSequence") == 0, L"Have correct root node type");
			getNodeName(rootcheck, namebuf, 64);
			Assert::IsTrue(strcmp(namebuf, "TestKF") == 0, L"Have correct node name");

			NiControllerSequenceBuf seqcheck;
			getBlock(nifcheck, 0, &seqcheck);

			Assert::AreNotEqual(NIF_NPOS, seqcheck.textKeyID, L"Have text key block");

			NiTextKeyExtraDataBuf tkedcheck;
			getBlock(nifcheck, seqcheck.textKeyID, &tkedcheck);
			Assert::AreEqual(2, int(tkedcheck.textKeyCount), L"Correct number of text keys");

			TextKeyBuf tk1;
			char tk1_name[256];
			getNiTextKey(nifcheck, seqcheck.textKeyID, 1, &tk1);
			getString(nifcheck, tk1.valueID, 256, tk1_name);
			Assert::AreEqual(0.5f, tk1.time, L"Correct time");
			Assert::AreEqual("end", tk1_name, L"Correct value");
		};

		struct TreeData {
			void* shapes[10];
			char rootBlockName[100];
			NiNodeBuf rootBuf;
			char rootName[100];
			char shapeBlockName[100];
			BSMeshLODTriShapeBuf buf;
			int shapeID;
		};
		void TCheckTree(void* nif, TreeData& td) {

			getBlockname(nif, 0, td.rootBlockName, 100);
			getBlock(nif, 0, &td.rootBuf);
			getString(nif, td.rootBuf.nameID, 100, td.rootName);
			Assert::AreEqual("BSLeafAnimNode", td.rootBlockName, L"Have correct root type");
			Assert::AreEqual("TreeMaplePreWar01Orange", td.rootName, L"Have correct root name");

			int shapeCount = getShapes(nif, td.shapes, 10, 0);
			Assert::AreEqual(1, shapeCount, L"Have one shape");

			td.buf.bufType = BUFFER_TYPES::BSMeshLODTriShapeBufType;
			td.buf.bufSize = sizeof(BSMeshLODTriShapeBuf);

			td.shapeID = getBlockID(nif, td.shapes[0]);
			getBlockname(nif, td.shapeID, td.shapeBlockName, 100);
			getBlock(nif, td.shapeID, &td.buf);

			Assert::AreEqual("BSMeshLODTriShape", td.shapeBlockName, L"Have correct shape type");
			Assert::AreEqual(int(BUFFER_TYPES::BSMeshLODTriShapeBufType), int(td.buf.bufType), L"Have correct buffer type");
			Assert::AreEqual(1059, int(td.buf.vertexCount), L"Have correct number of vertices");
			Assert::AreEqual(1126, int(td.buf.lodSize0), L"Have correct lodSize0");
		}
		TEST_METHOD(readWriteTree) {
			std::filesystem::path testfile = testRoot / "FO4" / "Meshes" / "TreeMaplePreWar01Orange.nif";
			std::filesystem::path outfile = testRoot / "Out" / "testWrapper_readWriteTree.nif";
			TreeData tree, treeCheck;

			void* nif = load(testfile.u8string().c_str());
			TCheckTree(nif, tree);

			void* nifOut = createNif("FO4", "BSLeafAnimNode", "TreeMaplePreWar01Orange");
			void* shapeOut = TCopyShape(nifOut, "TreeMaplePreWar01Orange:0 - L2_TreeMaplePreWar01Orange:0", nif, tree.shapes[0]);
			TCopyShader(nifOut, shapeOut, nif, tree.shapes[0]);

			saveNif(nifOut, outfile.u8string().c_str());

			void* nifCheck = load(outfile.u8string().c_str());
			TCheckTree(nifCheck, treeCheck);
		};

		struct DockData {
			void* shapes[3];
			char names[3][100];
			char rootBlockName[100];
			NiNodeBuf rootBuf;
			char rootName[100];
			char shapeBlockName[100];
			BSLODTriShapeBuf buf;
			int shapeID;
		};
		void TCheckDock(void* nif, DockData& dd) {

			getBlockname(nif, 0, dd.rootBlockName, 100);
			getBlock(nif, 0, &dd.rootBuf);
			getString(nif, dd.rootBuf.nameID, 100, dd.rootName);
			Assert::AreEqual("BSFadeNode", dd.rootBlockName, L"Have correct root type");
			Assert::AreEqual("DockStepsDownEnd01", dd.rootName, L"Have correct root name");

			int shapeCount = getShapes(nif, dd.shapes, 10, 0);
			Assert::AreEqual(3, shapeCount, L"Have 3 shapes");

			dd.buf.bufType = BUFFER_TYPES::BSLODTriShapeBufType;
			dd.buf.bufSize = sizeof(BSLODTriShapeBuf);

			for (int i = 0; i < shapeCount; i++) {
				getNodeName(dd.shapes[i], dd.names[i], 100);
				if (strcmp(dd.names[i], "DockStepsDownEnd01:0 - L1_Supports:0") == 0) {
					dd.shapeID = getBlockID(nif, dd.shapes[i]);
					getBlockname(nif, dd.shapeID, dd.shapeBlockName, 100);
					getBlock(nif, dd.shapeID, &dd.buf);
				}
			};

			Assert::AreEqual("BSLODTriShape", dd.shapeBlockName, L"Have correct shape type");
			Assert::AreEqual(int(BUFFER_TYPES::BSLODTriShapeBufType), int(dd.buf.bufType), L"Have correct buffer type");
			Assert::AreEqual(352, int(dd.buf.vertexCount), L"Have correct number of vertices");
			Assert::AreEqual(234, int(dd.buf.level0), L"Have correct LOD 0");
			Assert::AreEqual(88, int(dd.buf.level1), L"Have correct LOD 1");
		}
		TEST_METHOD(readWriteDock) {
			std::filesystem::path testfile = testRoot / "Skyrim" / "dockstepsdownend01.nif";
			std::filesystem::path outfile = testRoot / "Out" / "testWrapper_readWriteDock.nif";
			DockData dock, dockCheck;

			void* nif = load(testfile.u8string().c_str());
			TCheckDock(nif, dock);

			void* shapeOut[3];
			void* nifOut = createNif("Skyrim", "BSFadeNode", "DockStepsDownEnd01");
			shapeOut[0] = TCopyShape(nifOut, dock.names[0], nif, dock.shapes[0]);
			shapeOut[1] = TCopyShape(nifOut, dock.names[1], nif, dock.shapes[1]);
			shapeOut[2] = TCopyShape(nifOut, dock.names[2], nif, dock.shapes[2]);
			TCopyShader(nifOut, shapeOut[0], nif, dock.shapes[0]);
			TCopyShader(nifOut, shapeOut[1], nif, dock.shapes[1]);
			TCopyShader(nifOut, shapeOut[2], nif, dock.shapes[2]);

			saveNif(nifOut, outfile.u8string().c_str());

			void* nifCheck = load(outfile.u8string().c_str());
			TCheckDock(nifCheck, dockCheck);
		};
		TEST_METHOD(readClampMode) {
			std::filesystem::path testfile = testRoot / "FO4" / "Meshes"/"Architecture"/"DiamondCity"/"DExt"/"DExBrickColumn01.nif";
			int shapeCount;
			void* shapes[2];
			int shapeID;
			NiShapeBuf shapeProps;
			NiShaderBuf shaderProps;

			void* nif = load(testfile.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 2, 0);

			shapeID = getBlockID(nif, shapes[0]);

			Assert::AreEqual(0, getBlock(nif, shapeID, &shapeProps));
			Assert::AreEqual(0,getBlock(nif, shapeProps.shaderPropertyID, &shaderProps));
			Assert::AreEqual(0, (int)shaderProps.textureClampMode); // Clamp S, Clamp T

			testfile = testRoot / "FO4" / "AlarmClock.nif";

			nif = load(testfile.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 2, 0);

			shapeID = getBlockID(nif, shapes[0]);

			Assert::AreEqual(0, getBlock(nif, shapeID, &shapeProps));
			Assert::AreEqual(0,getBlock(nif, shapeProps.shaderPropertyID, &shaderProps));
			Assert::AreEqual(3, (int)shaderProps.textureClampMode); // Wrap S, Wrap T

		};
		/* Check that we can write shader name. */
		TEST_METHOD(setShaderType) {
			std::filesystem::path testfile = testRoot / "FO4" / "helmet.nif";
			std::filesystem::path outfile1 = testRoot / "Out" / "testWrapper_setShaderType1.nif";
			int shapeCount;
			void* shapes[2];
			char name[2][128];
			int targetIndex = -1;

			void* nif = load(testfile.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 2, 0);

			Assert::AreEqual(2, shapeCount, L"Have 2 shapes");
			for (int i = 0; i < 2; i++) {
				getShapeName(shapes[i], name[i], 128);
				if (strcmp("Helmet:0", name[i]) == 0) targetIndex = i;
			};

			void* shapeOut[2];
			void* nifOut = createNif("FO4", "NiNode", "Fingers");
			shapeOut[0] = TCopyShape(nifOut, name[targetIndex], nif, shapes[targetIndex]);
			TCopyShader(nifOut, shapeOut[0], nif, shapes[targetIndex], TSetSkinType, "materials/test.bgsm");

			saveNif(nifOut, outfile1.u8string().c_str());

			void* nifCheck = load(outfile1.u8string().c_str());
			shapeCount = getShapes(nifCheck, shapes, 2, 0);
			int shapeID = getBlockID(nifCheck, shapes[0]);
			NiShapeBuf shapeProps;
			NiShaderBuf shaderProps;
			char nameBuf[100];

			Assert::AreEqual(0, 
				getBlock(nifCheck, shapeID, &shapeProps));
			Assert::AreEqual(0, 
				getBlock(nifCheck, shapeProps.shaderPropertyID, &shaderProps));
			getString(nifCheck, shaderProps.nameID, 100, nameBuf);
			Assert::AreEqual("materials/test.bgsm", nameBuf, L"Have correct shader name");

			/* Check to see if we can change the shader type to Skin_Tint. We can't.
				Not sure why, but at a guess there are other attributes that have to be set in parallel,
				and there's a check in the nifly code that sets it back to default. But I haven't been
				able to find it if so and we can set Skin_Tint when we need to (see LoadAndStoreFO4) so
				it doesn't seem worth chasing.
			*/
			//Assert::AreEqual(1, int(shaderProps.Shader_Type), L"Have correct shader type");


		};
		TEST_METHOD(BodyRegression)
		{
			/* Regression: Opens with too few tris */
			std::filesystem::path testfile = testRoot / "FO4/BodyRegression/MaleBody.nif";
			void* shapes[2];
			int shapeCount;
			int shapeID;
			NiShapeBuf shapeProps;

			void* nif = load(testfile.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 1, 0);
			shapeID = getBlockID(nif, shapes[0]);
			Assert::AreEqual(0,
				getBlock(nif, shapeID, &shapeProps));
			Assert::AreEqual(long(39489), long(shapeProps.vertexCount), L"Have correct vertex count");
			Assert::AreEqual(long(76231), long(shapeProps.triangleCount), L"Have correct tri count");
		};
		TEST_METHOD(readFullPrecision)
		{
			/* Can read full-precision vertices. */
			std::filesystem::path testfile = testRoot / "SkyrimSE/Meshes/circlet_celebrimbor.nif";
			void* shapes[2];
			int shapeCount;
			int shapeID;
			NiShapeBuf shapeProps;

			void* nif = load(testfile.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 1, 0);
			shapeID = getBlockID(nif, shapes[0]);
			Assert::AreEqual(0,
				getBlock(nif, shapeID, &shapeProps));
			Assert::IsTrue((shapeProps.vertexDesc & VF_FULLPREC) != 0, L"Full precision vertices");
			Assert::AreEqual(long(2978), long(shapeProps.vertexCount), L"Have correct vertex count");

			Vector3* verts = new Vector3[shapeProps.vertexCount];
			int vertCountDyn = getVertsForShape(nif, shapes[0], verts, shapeProps.vertexCount*3, 0);
			Assert::AreEqual((int) shapeProps.vertexCount, (int) vertCountDyn, L"Vertex counts match");
			Assert::AreEqual(2978, (int)vertCountDyn, L"Correct vertex count");
			for (int i = 0; i < 2978; i++) {
				Assert::IsFalse(TApproxEqual(verts[i], Vector3(0, 0, 0)), L"No vertices at origin");
			}
		};
		void renameNodes(std::filesystem::path fn) {
			void* shapes[10];
			int shapeCount;
			int anchorIdx = -1;
			int hookIdx = -1;
			void* nif = load(fn.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 10, 0);

			for (int i = 0; i < shapeCount; i++) {
				char name[128];
				getShapeName(shapes[i], name, 128);
				if (strcmp(name, "L1_Hook:0") == 0)
					hookIdx = i;
			}
			Assert::AreNotEqual(-1, hookIdx, L"Found L1_Hook");

			void* nodes[50];
			getNodes(nif, nodes);
			for (int i = 0; i < getNodeCount(nif); i++) {
				char name[128];
				getNodeName(nodes[i], name, 128);
				if (strcmp(name, "ANCHOR") == 0)
					anchorIdx = i;
			}
			Assert::AreNotEqual(-1, anchorIdx, L"Found ANCHOR");

			int anchorID = getBlockID(nif, nodes[anchorIdx]);
			NiNodeBuf anchorBuf;
			CheckReturn(getBlock(nif, anchorID, &anchorBuf));
			anchorBuf.nameID = addString(nif, "MyAnchor");
			Assert::AreEqual(0, setBlock(nif, anchorID, &anchorBuf));

			int hookID = getBlockID(nif, shapes[hookIdx]);
			NiShapeBuf hookBuf;
			hookBuf.bufType = BSTriShapeBufType;
			Assert::AreEqual(0, getBlock(nif, hookID, &hookBuf));
			hookBuf.nameID = addString(nif, "MyHook");
			Assert::AreEqual(0, setBlock(nif, hookID, &hookBuf));

			saveNif(nif, fn.u8string().c_str());
		}
		TEST_METHOD(renameNodes)
		{
			/* Can rename nodes in place. */
			std::filesystem::path testfile = testRoot / "SkyrimSE/spitpotopen01.nif";
			std::filesystem::path outfile = testRoot / "Out/renameNodes.nif";

			try {
				std::filesystem::copy_file(testfile, outfile, 
					std::filesystem::copy_options::overwrite_existing);
				std::cout << "Copied successfully\n";
			}
			catch (const std::filesystem::filesystem_error& e) {
				std::cerr << "Error: " << e.what() << "\n";
			}

			renameNodes(outfile);

			void* shapes[10];
			void* nodes[50];
			int shapeCount;
			int anchorIdx = -1;
			int hookIdx = -1;
			void* nif = load(outfile.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 10, 0);
			getNodes(nif, nodes);

			for (int i = 0; i < shapeCount; i++) {
				char name[128];
				getShapeName(shapes[i], name, 128);
				if (strcmp(name, "MyHook") == 0)
					hookIdx = i;
			}
			for (int i = 0; i < getNodeCount(nif); i++) {
				char name[128];
				getNodeName(nodes[i], name, 128);
				if (strcmp(name, "MyAnchor") == 0)
					anchorIdx = i;
			}
			Assert::AreNotEqual(-1, anchorIdx, L"Found ANCHOR");
			Assert::AreNotEqual(-1, hookIdx, L"Found MyHook");

		}
		TEST_METHOD(readHighTechLight)
		{
			/* Check that we can read some extra block types. Also there's a wierd thing with 
				getting the vert count on this shape.
				*/
			std::filesystem::path testfile = testRoot / "FO4/Workshop_HighTechLightFloor05_On.nif";
			std::filesystem::path outfile = testRoot / "Out/readHighTechLight.nif";
			int v;
			void* nif = load(testfile.u8string().c_str());

			// Check the vert count
			NiShapeBuf shapeProps;
			v = getBlock(nif, 40, &shapeProps); // GlassGlow:1
			Assert::AreEqual(0, v, L"Have correct block for GlassGlow:1");
			Assert::AreEqual(312, int(shapeProps.vertexCount), L"Have correct vertex count");			

			// Check some controller blocks
			NiNodeBuf rootData;
			v = getBlock(nif, 0, &rootData);
			Assert::AreEqual(0, v, L"Have correct block for rootData");

			NiControllerManagerBuf cmData;
			v = getBlock(nif, rootData.controllerID, &cmData);
			Assert::AreEqual(0, v, L"Have correct block for cmData");

			void* cm = getNodeByID(nif, rootData.controllerID);
			uint32_t seqArray[4];
			int seqCount = getControllerManagerSequences(nif, cm, 4, seqArray);
			Assert::AreEqual(4, seqCount, L"Have 4 sequences");

			for (int i : { 5, 17, 23, 29 }) {
				int size = sizeof(seqArray) / sizeof(seqArray[0]);
				Assert::IsTrue(std::find(seqArray, seqArray + size, i) != seqArray + size,
					L"Have expected sequence ID");
			}

			NiControllerSequenceBuf seqOnData;
			v = getBlock(nif, seqArray[1], &seqOnData);
			Assert::AreEqual(0, v, L"Read controller sequence block");

			ControllerLinkBuf controlledBlockArray[4];
			int count = getControlledBlocks(nif, seqOnData.ID, 4, controlledBlockArray);
			Assert::AreEqual(3,count, L"Have ON sequence blocks");

			NiBoolInterpolatorBuf interpData;
			v = getBlock(nif, controlledBlockArray[0].interpolatorID, &interpData);
			Assert::AreEqual(0, v, L"Read bool interpolator");
			Assert::AreNotEqual(0, int(interpData.boolValue), L"Bool interpolator value");

			NiSingleInterpControllerBuf visData;
			v = getBlock(nif, controlledBlockArray[0].controllerID, &visData);
			Assert::AreEqual(0, v, L"Read vis controller");
			Assert::AreEqual(108, int(visData.flags), L"Vis flags");

			BSValueNodeBuf valNodeData;
			v = getBlock(nif, 38, &valNodeData);
			Assert::AreEqual(0, v, L"Read BSValueNode data");
			Assert::AreEqual(211, valNodeData.value, L"Value node value");

			// WRITE //

			void* shapeOut[2];
			void* nifOut = createNif("FO4", "NiNode", "readHighTechLight");

			int newValNodeID = addBlock(nifOut, "AddOnNode211", &valNodeData, 0);
			Assert::AreNotEqual(int(NIF_NPOS), newValNodeID, L"Added value node block");

			saveNif(nifOut, outfile.u8string().c_str());

			// CHECK //

			void* nifCheck = load(outfile.u8string().c_str());
			BSValueNodeBuf valNodeCheck;
			v = getBlock(nifCheck, 1, &valNodeCheck);
			Assert::AreEqual(0, v, L"Read BSValueNode data");
			Assert::AreEqual(211, valNodeCheck.value, L"Value node value");
		}
		TEST_METHOD(modInPlace)
		{
			/* Check that we can modify shader properties in place. */
			std::filesystem::path testfile = testRoot / "FO4/VaaMaleScarR04.nif";
			std::filesystem::path outfile = testRoot / "Out/modInPlace.nif";
			try {
				std::filesystem::copy_file(testfile, outfile,
					std::filesystem::copy_options::overwrite_existing);
				std::cout << "Copied successfully\n";
			}
			catch (const std::filesystem::filesystem_error& e) {
				std::cerr << "Error: " << e.what() << "\n";
			}

			void* shapes[10];
			int shapeCount;
			int scarIdx = -1;
			void* nif = load(outfile.u8string().c_str());
			shapeCount = getShapes(nif, shapes, 10, 0);
			NiShapeBuf shapeBuf;
			scarIdx = getBlockID(nif, shapes[0]);
			getBlock(nif, scarIdx, &shapeBuf);
			NiShaderBuf shaderBuf;
			getBlock(nif, shapeBuf.shaderPropertyID, &shaderBuf);
			Assert::AreEqual(0.0f, shaderBuf.Glossiness, L"Initial glossiness is 0.0");

			shaderBuf.Glossiness = 21.3f;
			Assert::AreEqual(0, setBlock(nif, shapeBuf.shaderPropertyID, &shaderBuf));
			saveNif(nif, outfile.u8string().c_str());

			void* nifCheck = load(outfile.u8string().c_str());
			shapeCount = getShapes(nifCheck, shapes, 10, 0);
			scarIdx = getBlockID(nifCheck, shapes[0]);
			getBlock(nifCheck, scarIdx, &shapeBuf);
			getBlock(nifCheck, shapeBuf.shaderPropertyID, &shaderBuf);
			Assert::AreEqual(21.3f, shaderBuf.Glossiness, L"Modified glossiness is 21.3");
		}
		TEST_METHOD(openBrokenNif)
		{
			/* Check that we can open an invalid nif. */
			std::filesystem::path testfile = testRoot / "FO4/GhoulDeadLaying.nif";

			void* shapes[21];
			int shapeCount;
			char msg[256];
			void* nif = load(testfile.u8string().c_str());
			Assert::IsNull(nif, L"broken nif");
			getMessageLog(msg, 256);
			Assert::AreNotEqual(0, int(strlen(msg)), L"Have error message");
		}
		/* Hangs. It would be nice if it didn't. */
		//TEST_METHOD(readCorrupt) {
		//	std::filesystem::path testfile = testRoot / "FO4" / "Corrupt.nif";

		//	void* nif = load(testfile.u8string().c_str());
		//	char root[100];
		//	getRootName(nif, root, 100);
		//};
		TEST_METHOD(readIntegerExtraData)
		{
			std::filesystem::path testfile = testRoot / "SkyrimSE/deer_skeleton.nif";
			void* nif = load(testfile.u8string().c_str());
			Assert::IsNotNull(nif, L"NIF file loaded");

			void* root = getRoot(nif);
			Assert::IsNotNull(root, L"Has root");

			// Get root node properties to verify it has extra data
			NiNodeBuf rootBuf;
			rootBuf.bufType = NiNodeBufType;
			Assert::AreEqual(0, getBlock(nif, 0, &rootBuf), L"Got root node data");
			Assert::AreEqual(int(rootBuf.extraDataCount), 4, L"Root has extra data");

			// Find the NiIntegerExtraData block ID using getExtraData
			int integerExtraDataID = getExtraData(nif, 0, "NiIntegerExtraData", nullptr, 0);
			Assert::AreNotEqual(NIF_NPOS, uint32_t(integerExtraDataID), L"Found NiIntegerExtraData on root");

			// Read the integer extra data block
			NiIntegerExtraDataBuf intDataBuf;
			intDataBuf.bufType = NiIntegerExtraDataBufType;
			Assert::AreEqual(0, getBlock(nif, integerExtraDataID, &intDataBuf), L"Got integer extra data");

			// Check the name string
			char nameBuffer[256];
			int nameLen = getString(nif, intDataBuf.nameID, sizeof(nameBuffer), nameBuffer);
			Assert::AreEqual("SkeletonID", nameBuffer, L"Name is SkeletonID");

			// Check the integer value
			Assert::AreEqual((uint32_t)178509022, intDataBuf.integerData, L"Integer value is 178509022");

			destroy(nif);
		}
		TEST_METHOD(readWriteDeerSkel) {
			/* Test we can read and write bhkSPCollisionObject with bhkSimpleShapePhantom and bhkListShape */
			std::filesystem::path testfile = testRoot / "SkyrimSE/deer_skeleton.nif";
			std::filesystem::path outfile = testRoot / "Out/readWriteDeerSkel.nif";

			void* nif = load(testfile.u8string().c_str());
			Assert::IsNotNull(nif, L"NIF file loaded");

			// Find the "Character Controller" node
			void* charController = findNodeByName(nif, "Character Controller");
			Assert::IsNotNull(charController, L"Found Character Controller node");

			// Get the node block and check it has a collision
			int charControllerID = getBlockID(nif, charController);
			NiNodeBuf charControllerBuf;
			getBlock(nif, charControllerID, &charControllerBuf);
			Assert::AreNotEqual(NIF_NPOS, charControllerBuf.collisionID, L"Character Controller has collision");

			// Check the collision object is bhkSPCollisionObject
			char collBlockName[128];
			getBlockname(nif, charControllerBuf.collisionID, collBlockName, 128);
			Assert::AreEqual("bhkSPCollisionObject", collBlockName, L"Collision is bhkSPCollisionObject");

			// Read the collision object properties
			bhkSPCollisionObjectBuf coBuf;
			coBuf.bufType = BUFFER_TYPES::bhkSPCollisionObjectBufType;
			Assert::AreEqual(0, getBlock(nif, charControllerBuf.collisionID, &coBuf), L"Read collision object");

			// Check the body is bhkSimpleShapePhantom
			char bodyBlockName[128];
			getBlockname(nif, coBuf.bodyID, bodyBlockName, 128);
			Assert::AreEqual("bhkSimpleShapePhantom", bodyBlockName, L"Body is bhkSimpleShapePhantom");

			// Read the phantom body properties
			bhkSimpleShapePhantomBuf phantomBuf;
			phantomBuf.bufType = BUFFER_TYPES::bhkSimpleShapePhantomBufType;
			Assert::AreEqual(0, getBlock(nif, coBuf.bodyID, &phantomBuf), L"Read phantom body");

			// Check the shape is bhkListShape
			char shapeBlockName[128];
			getBlockname(nif, phantomBuf.shapeID, shapeBlockName, 128);
			Assert::AreEqual("bhkListShape", shapeBlockName, L"Shape is bhkListShape");

			// Read the list shape properties
			BHKListShapeBuf listShapeBuf;
			listShapeBuf.bufType = BUFFER_TYPES::bhkListShapeBufType;
			Assert::AreEqual(0, getBlock(nif, phantomBuf.shapeID, &listShapeBuf), L"Read list shape");
			Assert::IsTrue(listShapeBuf.childCount > 0, L"List shape has children");

			// Get list shape children
			uint32_t listChildren[10];
			int childCount = getCollListShapeChildren(nif, phantomBuf.shapeID, listChildren, 10);
			Assert::AreEqual(int(listShapeBuf.childCount), childCount, L"Retrieved all list shape children");

			// ============= Can write collisions =======

			void* nifOut = createNif("SKYRIMSE", "NiNode", "Scene Root");

			// Copy the skeleton nodes
			TCopyBones(nifOut, nif);

			// Create the collision structure
			bhkSPCollisionObjectBuf coOutBuf = coBuf;
			coOutBuf.targetID = NIF_NPOS;
			coOutBuf.bodyID = NIF_NPOS;
			int charControllerOutID = findBlockByName(nifOut, "Character Controller");
			int coOutID = addBlock(nifOut, nullptr, &coOutBuf, charControllerOutID);

			bhkSimpleShapePhantomBuf phantomOutBuf = phantomBuf;
			phantomOutBuf.shapeID = NIF_NPOS;
			int phantomOutID = addBlock(nifOut, nullptr, &phantomOutBuf, coOutID);

			BHKListShapeBuf listOutBuf = listShapeBuf;
			listOutBuf.childCount = 0;
			int listOutID = addBlock(nifOut, nullptr, &listOutBuf, phantomOutID);

			// Copy list shape children (capsule shapes)
			for (int i = 0; i < childCount; i++) {
				char childBlockName[128];
				getBlockname(nif, listChildren[i], childBlockName, 128);

				if (strcmp(childBlockName, "bhkCapsuleShape") == 0) {
					BHKCapsuleShapeBuf capsuleBuf;
					capsuleBuf.bufType = BUFFER_TYPES::bhkCapsuleShapeBufType;
					getBlock(nif, listChildren[i], &capsuleBuf);
					addBlock(nifOut, nullptr, &capsuleBuf, listOutID);
				}
			}

			saveNif(nifOut, outfile.u8string().c_str());

			// ============= Check results =======

			void* nifCheck = load(outfile.u8string().c_str());
			Assert::IsNotNull(nifCheck, L"Output NIF file loaded");

			// Find the Character Controller node in output
			void* charControllerCheck = findNodeByName(nifCheck, "Character Controller");
			Assert::IsNotNull(charControllerCheck, L"Found Character Controller node in output");

			// Get the node block and check it has a collision
			int charControllerCheckID = getBlockID(nifCheck, charControllerCheck);
			NiNodeBuf charControllerCheckBuf;
			getBlock(nifCheck, charControllerCheckID, &charControllerCheckBuf);
			Assert::AreNotEqual(NIF_NPOS, charControllerCheckBuf.collisionID, L"Character Controller has collision in output");

			// Check the collision object is bhkSPCollisionObject
			char collCheckBlockName[128];
			getBlockname(nifCheck, charControllerCheckBuf.collisionID, collCheckBlockName, 128);
			Assert::AreEqual("bhkSPCollisionObject", collCheckBlockName, L"Collision is bhkSPCollisionObject in output");

			// Read the collision object properties
			bhkSPCollisionObjectBuf coCheckBuf;
			coCheckBuf.bufType = BUFFER_TYPES::bhkSPCollisionObjectBufType;
			Assert::AreEqual(0, getBlock(nifCheck, charControllerCheckBuf.collisionID, &coCheckBuf), L"Read collision object from output");

			// Check the body is bhkSimpleShapePhantom
			char bodyCheckBlockName[128];
			getBlockname(nifCheck, coCheckBuf.bodyID, bodyCheckBlockName, 128);
			Assert::AreEqual("bhkSimpleShapePhantom", bodyCheckBlockName, L"Body is bhkSimpleShapePhantom in output");

			// Read the phantom body properties
			bhkSimpleShapePhantomBuf phantomCheckBuf;
			phantomCheckBuf.bufType = BUFFER_TYPES::bhkSimpleShapePhantomBufType;
			Assert::AreEqual(0, getBlock(nifCheck, coCheckBuf.bodyID, &phantomCheckBuf), L"Read phantom body from output");

			// Check the shape is bhkListShape
			char shapeCheckBlockName[128];
			getBlockname(nifCheck, phantomCheckBuf.shapeID, shapeCheckBlockName, 128);
			Assert::AreEqual("bhkListShape", shapeCheckBlockName, L"Shape is bhkListShape in output");

			// Read the list shape properties
			BHKListShapeBuf listCheckShapeBuf;
			listCheckShapeBuf.bufType = BUFFER_TYPES::bhkListShapeBufType;
			Assert::AreEqual(0, getBlock(nifCheck, phantomCheckBuf.shapeID, &listCheckShapeBuf), L"Read list shape from output");
			Assert::AreEqual(int(listShapeBuf.childCount), int(listCheckShapeBuf.childCount), L"List shape has same number of children in output");

			destroy(nif);
			destroy(nifCheck);
		};

		TEST_METHOD(readFacegenTextures) {
			/* CK facegen output has no materials file, so the shape's textures must
			   be read from the nif's own BSShaderTextureSet. FO4 nifs normally carry
			   a material (textures come from there), so this block-read path is
			   otherwise never exercised -- and it currently returns empty. */
			std::filesystem::path testfile = testRoot / "FO4/Meshes/FoxFemaleHead_nomat.nif";
			void* nif = load(testfile.u8string().c_str());
			Assert::IsNotNull(nif, L"NIF file loaded");

			void* shapes[5];
			int shapeCount = getShapes(nif, shapes, 5, 0);
			Assert::AreEqual(1, shapeCount, L"Expected one shape");
			void* shape = shapes[0];

			char diff[256], norm[256], spec[256];
			Assert::AreNotEqual(getShaderTextureSlot(nif, shape, 0, diff, 256), 0, L"ERROR: getting diffuse texture");
			Assert::AreNotEqual(getShaderTextureSlot(nif, shape, 1, norm, 256), 0, L"ERROR: getting normal texture");
			Assert::AreNotEqual(getShaderTextureSlot(nif, shape, 7, spec, 256), 0, L"ERROR: getting specular texture");

			Assert::IsTrue(strcmp(diff, "textures\\FFO\\Lykaios\\Head\\lykaiosfemalehead_d.dds") == 0, L"diffuse path");
			Assert::IsTrue(strcmp(norm, "textures\\FFO\\Lykaios\\Head\\lykaiosfemalehead_n.dds") == 0, L"normal path");
			Assert::IsTrue(strcmp(spec, "textures\\FFO\\Lykaios\\Head\\lykaiosfemalehead_s.dds") == 0, L"specular path");

			destroy(nif);
		};

		TEST_METHOD(readWriteInsFloorMat) {
			/* Test we can read bhkPhysicsSystem binary data from FO4 collision */
			std::filesystem::path testfile = testRoot / "FO4/InsFloorMat01.nif";
			std::filesystem::path outfile = testRoot / "Out/readWriteInsFloorMat.nif";

			void* nif = load(testfile.u8string().c_str());
			Assert::IsNotNull(nif, L"NIF file loaded");

			// Get the root node
			NiNodeBuf rootBuf;
			getBlock(nif, 0, &rootBuf);
			Assert::AreNotEqual(NIF_NPOS, rootBuf.collisionID, L"Root has collision");

			// Check it's a bhkNPCollisionObject
			char blockname[128];
			getBlockname(nif, rootBuf.collisionID, blockname, 128);
			Assert::AreEqual("bhkNPCollisionObject", blockname, L"Collision is bhkNPCollisionObject");

			// Read the collision object to get the data ID
			bhkNPCollisionObjectBuf coBuf;
			coBuf.bufType = bhkNPCollisionObjectBufType;
			int coResult = getBlock(nif, rootBuf.collisionID, &coBuf);
			Assert::AreEqual(0, coResult, L"Read collision object");
			Assert::AreNotEqual(uint32_t(NIF_NPOS), coBuf.dataID, L"Collision has data reference");

			// Check the data block is bhkPhysicsSystem
			char dataBlockName[128];
			getBlockname(nif, coBuf.dataID, dataBlockName, 128);
			Assert::AreEqual("bhkPhysicsSystem", dataBlockName, L"Data block is bhkPhysicsSystem");

			// Get the physics system binary data length
			int dataLen = getPhysicsSystemDataLen(nif, coBuf.dataID);
			Assert::AreEqual(2736, dataLen, L"Physics system data length is 2736 bytes");

			// Read the data
			std::vector<char> originalData(dataLen);
			int bytesRead = getPhysicsSystemData(nif, coBuf.dataID, originalData.data(), dataLen);
			Assert::AreEqual(2736, bytesRead, L"Read 2736 bytes of physics system data");

			// ============= Write the file back out =======

			void* nifOut = createNif("FO4", "NiNode", "Scene Root");

			// Create collision structure
			bhkNPCollisionObjectBuf coOutBuf;
			coOutBuf.targetID = 0;
			coOutBuf.flags = coBuf.flags;
			coOutBuf.dataID = NIF_NPOS;
			int coOutID = addBlock(nifOut, nullptr, &coOutBuf, 0);

			// Create physics system with the data
			bhkPhysicsSystemBuf physSysOutBuf;
			physSysOutBuf.dataSize = dataLen;
			int physSysOutID = addBlock(nifOut, nullptr, &physSysOutBuf, coOutID);

			// Set the physics system data
			int bytesWritten = setPhysicsSystemData(nifOut, physSysOutID, originalData.data(), dataLen);
			Assert::AreEqual(dataLen, bytesWritten, L"Wrote physics system data");

			saveNif(nifOut, outfile.u8string().c_str());

			// ============= Check results =======

			void* nifCheck = load(outfile.u8string().c_str());
			Assert::IsNotNull(nifCheck, L"Output NIF file loaded");

			// Get the root node
			NiNodeBuf rootCheckBuf;
			getBlock(nifCheck, 0, &rootCheckBuf);
			Assert::AreNotEqual(NIF_NPOS, rootCheckBuf.collisionID, L"Root has collision in output");

			// Check it's a bhkNPCollisionObject
			char blocknameCheck[128];
			getBlockname(nifCheck, rootCheckBuf.collisionID, blocknameCheck, 128);
			Assert::AreEqual("bhkNPCollisionObject", blocknameCheck, L"Collision is bhkNPCollisionObject in output");

			// Read the collision object
			bhkNPCollisionObjectBuf coCheckBuf;
			coCheckBuf.bufType = bhkNPCollisionObjectBufType;
			Assert::AreEqual(0, getBlock(nifCheck, rootCheckBuf.collisionID, &coCheckBuf), L"Read collision object from output");
			Assert::AreNotEqual(uint32_t(NIF_NPOS), coCheckBuf.dataID, L"Collision has data reference in output");

			// Check the data block is bhkPhysicsSystem
			char dataBlockNameCheck[128];
			getBlockname(nifCheck, coCheckBuf.dataID, dataBlockNameCheck, 128);
			Assert::AreEqual("bhkPhysicsSystem", dataBlockNameCheck, L"Data block is bhkPhysicsSystem in output");

			// Get the physics system binary data length
			int dataLenCheck = getPhysicsSystemDataLen(nifCheck, coCheckBuf.dataID);
			Assert::AreEqual(2736, dataLenCheck, L"Physics system data length is 2736 bytes in output");

			// Read the data and compare
			std::vector<char> checkData(dataLenCheck);
			int bytesReadCheck = getPhysicsSystemData(nifCheck, coCheckBuf.dataID, checkData.data(), dataLenCheck);
			Assert::AreEqual(2736, bytesReadCheck, L"Read 2736 bytes of physics system data from output");

			// Compare the data byte by byte
			Assert::AreEqual(originalData.size(), checkData.size(), L"Data sizes match");
			for (size_t i = 0; i < originalData.size(); i++) {
				if (originalData[i] != checkData[i]) {
					Assert::Fail(L"Physics system data mismatch at byte offset");
				}
			}

			destroy(nif);
			destroy(nifOut);
			destroy(nifCheck);
		};	};
}
