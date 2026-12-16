/*
* Wrapper layer to provide a DLL interface for Nifly.

  Data passed through simple buffers to prevent problems calling from different languages.
  
  Copyright (c) 2021, by Bad Dog
*/

/*
    TODO: Walk through and make sure all the memory allocated here gets released
    */
#include "pch.h" // use stdafx.h in Visual Studio 2017 and earlier
#include <iostream>
#include <filesystem>
#include <string>
#include <sstream>
#include <algorithm>
#include <limits>
#include <iterator>
#include "niffile.hpp"
#include "bhk.hpp"
#include "NiflyFunctions.hpp"
#include "NiflyWrapper.hpp"

const int NiflyDDLVersion[3] = { 30, 4, 0 };
 
using namespace nifly; 

/* ************************** UTILITY ************************** */

#define CheckID(shaperef) \
    if (!shaperef) { \
        niflydll::LogWriteEf("%s called on invalid node.", __FUNCTION__); \
        return 1; \
    }

#define CheckBuf(buf, expectedType, expectedBuf) \
    if (buf->bufType != expectedType || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }

#define CheckBuf2(buf, expectedType1, expectedType2, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2) || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }

#define CheckBuf3(buf, expectedType1, expectedType2, expectedType3, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2 && buf->bufType != expectedType3) || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }


#define CheckBuf4(buf, expectedType1, expectedType2, expectedType3, expectedType4, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2 && buf->bufType != expectedType3 && buf->bufType != expectedType4) || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }


#define CheckBuf5(buf, expectedType1, expectedType2, expectedType3, expectedType4, expectedType5, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2 && buf->bufType != expectedType3 && buf->bufType != expectedType4 && buf->bufType != expectedType5) || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }


#define CheckBuf6(buf, expectedType1, expectedType2, expectedType3, expectedType4, expectedType5, expectedType6, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2 && buf->bufType != expectedType3 && buf->bufType != expectedType4 && buf->bufType != expectedType5 && buf->bufType != expectedType6) || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }


#define CheckBuf7(buf, expectedType1, expectedType2, expectedType3, expectedType4, expectedType5, expectedType6, expectedType7, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2 && buf->bufType != expectedType3 && buf->bufType != expectedType4 && buf->bufType != expectedType5 && buf->bufType != expectedType6 && buf->bufType != expectedType7) || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }


#define CheckBuf8(buf, expectedType1, expectedType2, expectedType3, expectedType4, expectedType5, expectedType6, expectedType7, expectedType8, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2 && buf->bufType != expectedType3 \
        && buf->bufType != expectedType4 && buf->bufType != expectedType5 && buf->bufType != expectedType6 \
        && buf->bufType != expectedType7 && buf->bufType != expectedType8) || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }


#define CheckBuf9(buf, expectedType1, expectedType2, expectedType3, expectedType4, expectedType5, expectedType6, \
    expectedType7, expectedType8, expectedType9, expectedBuf) \
    if ((buf->bufType != expectedType1 && buf->bufType != expectedType2 && buf->bufType != expectedType3 \
        && buf->bufType != expectedType4 && buf->bufType != expectedType5 && buf->bufType != expectedType6 \
        && buf->bufType != expectedType7 && buf->bufType != expectedType8 && buf->bufType != expectedType9) \
        || buf->bufSize != sizeof(expectedBuf)) { \
    niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
    return 2; \
    }


/* Exception barrier for the exported functions. A C++ exception must never cross the C
   boundary--it takes the host process (Blender) down with it. Every exported function body
   is wrapped in NIFLY_GUARD_BEGIN ... NIFLY_GUARD_END(errorValue): an exception is logged
   (readable through getMessageLog) and the function returns errorValue instead. Functions
   returning a pointer give nullptr, bool gives false, int gives NIFLY_EXCEPTION_ERR--or 0 for
   the functions whose contract is "1 = success/found, 0 = failure". Void functions use
   NIFLY_GUARD_END_VOID and just log. */
const int NIFLY_EXCEPTION_ERR = -1;

#define NIFLY_GUARD_BEGIN try {

#define NIFLY_GUARD_CATCH_LOG \
    catch (const std::exception& e) { \
        niflydll::LogWriteEf("%s: exception: %s", __FUNCTION__, e.what()); \
    } \
    catch (...) { \
        niflydll::LogWriteEf("%s: unknown exception", __FUNCTION__); \
    }

#define NIFLY_GUARD_END(errval) } NIFLY_GUARD_CATCH_LOG return errval;

#define NIFLY_GUARD_END_VOID } NIFLY_GUARD_CATCH_LOG

using niflydll::copy_out;


void assignQ(float* dest, Quaternion source) {
    dest[0] = source.w;
    dest[1] = source.x;
    dest[2] = source.y;
    dest[3] = source.z;
}

void assignVec3(float* dest, Vector3 source) {
    dest[0] = source.x;
    dest[1] = source.y;
    dest[2] = source.z;
}

void XformToBuffer(float* xform, MatTransform& tmp) {
    int i = 0;
    xform[i++] = tmp.translation.x;
    xform[i++] = tmp.translation.y;
    xform[i++] = tmp.translation.z;
    xform[i++] = tmp.rotation[0][0];
    xform[i++] = tmp.rotation[0][1];
    xform[i++] = tmp.rotation[0][2];
    xform[i++] = tmp.rotation[1][0];
    xform[i++] = tmp.rotation[1][1];
    xform[i++] = tmp.rotation[1][2];
    xform[i++] = tmp.rotation[2][0];
    xform[i++] = tmp.rotation[2][1];
    xform[i++] = tmp.rotation[2][2];
    xform[i++] = tmp.scale;
}


/* ******************* NIF FILE MANAGEMENT ********************* */


enum TargetGame StrToTargetGame(const char* gameName) { 
    if (strcmp(gameName, "FO3") == 0) { return TargetGame::FO3; }
    else if (strcmp(gameName, "FONV") == 0) { return TargetGame::FONV; }
    else if (strcmp(gameName, "SKYRIM") == 0) { return TargetGame::SKYRIM; }
    else if (strcmp(gameName, "FO4") == 0) { return TargetGame::FO4; }
    else if (strcmp(gameName, "FO4VR") == 0) { return TargetGame::FO4VR; }
    else if (strcmp(gameName, "SKYRIMSE") == 0) { return TargetGame::SKYRIMSE; }
    else if (strcmp(gameName, "SKYRIMVR") == 0) { return TargetGame::SKYRIMVR; }
    else if (strcmp(gameName, "FO76") == 0) { return TargetGame::FO76; }
    else if (strcmp(gameName, "SF") == 0) { return TargetGame::SF; }
    else if (strcmp(gameName, "STARFIELD") == 0) { return TargetGame::SF; }
    else { return TargetGame::SKYRIM; }
}

NIFLY_API void* load(const char8_t* filename) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = new NifFile();
    NifLoadOptions options;

    // **Expanded options not yet in Nifly
    //if (const char* index = strstr(filename, "\\meshes")) {
    //    options.loadMaterials = true;
    //    options.projectRoot = std::string(filename, index);
    //}
    try
    {
        int errval = nif->Load(std::filesystem::path(filename), options);

        if (errval == 0) return nif;

        if (errval == 1) niflydll::LogWrite("File does not exist or is not a nif");
        if (errval == 2) niflydll::LogWrite("File is not a nif format we can read");

        return nullptr;
    }
    catch (const std::exception& e)
    {
        niflydll::LogWrite("ERROR: " + std::string(e.what()));
        return nullptr;
    }
    catch (...)
    {
		niflydll::LogWrite("ERROR: Unknown exception on file load");
        return nullptr;
    }
    NIFLY_GUARD_END(nullptr)
}

NIFLY_API void* getRoot(void* f) 
/* Return the root node of the file.
    KF files may not have a NiNode as the root, so do the work here.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* theNif = static_cast<NifFile*>(f);
    NiHeader hdr = theNif->GetHeader();
    return hdr.GetBlock<NiObject>(0u);
    NIFLY_GUARD_END(nullptr)
}

NIFLY_API int getRootName(void* f, char* buf, int len) {
    NIFLY_GUARD_BEGIN
    NifFile* theNif = static_cast<NifFile*>(f);
    NiHeader* hdr = &theNif->GetHeader();

    std::string name;
    nifly::NiObjectNET* root = theNif->GetRootNode();
    if (root)
        name = root->name.get();
    else {
        nifly::NiSequence* root = hdr->GetBlock<NiSequence>(uint32_t(0));
        name = root->name.get();
    }
    copy_out(buf, len, name);
    return int(name.length());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getGameName(void* f, char* buf, int len) {
    NIFLY_GUARD_BEGIN
    NifFile* theNif = static_cast<NifFile*>(f);
    NiHeader hdr = theNif->GetHeader();
    NiVersion vers = hdr.GetVersion();
    std::string name = "";
    if (vers.IsFO3()) { name = "FO3"; }
    else if (vers.IsSK()) { name = "SKYRIM"; }
    else if (vers.IsSSE()) { name = "SKYRIMSE"; }
    else if (vers.IsFO4()) { name = "FO4"; }
    else if (vers.IsFO76()) { name = "FO76"; }
    else if (vers.IsSF()) { name = "SF"; }

    copy_out(buf, len, name);
    return int(name.length());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API const int* getVersion() {
    NIFLY_GUARD_BEGIN
    return NiflyDDLVersion;
    NIFLY_GUARD_END(nullptr)
};

NIFLY_API void* nifCreate() {
    NIFLY_GUARD_BEGIN
    return new NifFile;
    NIFLY_GUARD_END(nullptr)
}

NIFLY_API void destroy(void* f) {
    NIFLY_GUARD_BEGIN
    NifFile* theNif = static_cast<NifFile*>(f);
    if (theNif) {
        theNif->Clear();
        delete theNif;
    }
    NIFLY_GUARD_END_VOID
}

void SetNifVersionWrap(NifFile* nif, enum TargetGame targ, const char* rootType, std::string name) {
    NiVersion version;

    switch (targ) {
    case TargetGame::FO3:
    case TargetGame::FONV:
        version.SetFile(V20_2_0_7);
        version.SetUser(11);
        version.SetStream(34);
        break;
    case TargetGame::SKYRIM:
        version.SetFile(V20_2_0_7);
        version.SetUser(12);
        version.SetStream(83);
        break;
    case TargetGame::FO4:
    case TargetGame::FO4VR:
        version.SetFile(V20_2_0_7);
        version.SetUser(12);
        version.SetStream(130);
        break;
    case TargetGame::SKYRIMSE:
    case TargetGame::SKYRIMVR:
        version.SetFile(V20_2_0_7);
        version.SetUser(12);
        version.SetStream(100);
        break;
    case TargetGame::FO76:
        version.SetFile(V20_2_0_7);
        version.SetUser(12);
        version.SetStream(155);
        break;
    case TargetGame::SF:
        // Starfield: file 20.2.0.7, user 12, stream 172-175 (vanilla assets use 173).
        version.SetFile(V20_2_0_7);
        version.SetUser(12);
        version.SetStream(173);
        break;
    }

    nif->Create(version);

    /* Replace the default root node with the requested type. Register the name
       in the header string table so it round-trips through nameID lookups
       (NiSequence reads via nameID; without the index the name reads empty
       until the file is saved and reopened).
    */
    auto& hdr = nif->GetHeader();
    if (strcmp(rootType, "BSFadeNode") == 0) {
        hdr.DeleteBlock(0u);
        auto rootNode = std::make_unique<BSFadeNode>();
        rootNode->name.get() = name;
        rootNode->name.SetIndex(hdr.AddOrFindStringId(name));
        hdr.AddBlock(std::move(rootNode));
    }
    else if (strcmp(rootType, "BSLeafAnimNode") == 0) {
        hdr.DeleteBlock(0u);
        auto rootNode = std::make_unique<BSLeafAnimNode>();
        rootNode->name.get() = name;
        rootNode->name.SetIndex(hdr.AddOrFindStringId(name));
        hdr.AddBlock(std::move(rootNode));
    }
    else if (strcmp(rootType, "BSTreeNode") == 0) {
        hdr.DeleteBlock(0u);
        auto rootNode = std::make_unique<BSTreeNode>();
        rootNode->name.get() = name;
        rootNode->name.SetIndex(hdr.AddOrFindStringId(name));
        hdr.AddBlock(std::move(rootNode));
    }
    else if (strcmp(rootType, "NiControllerSequence") == 0) {
        hdr.DeleteBlock(0u);
        auto rootNode = std::make_unique<NiControllerSequence>();
        rootNode->name.get() = name;
        rootNode->name.SetIndex(hdr.AddOrFindStringId(name));
        hdr.AddBlock(std::move(rootNode));
    }
    else {
        auto rootNode = hdr.GetBlock<NiNode>(0u);
        rootNode->name.get() = name;
        rootNode->name.SetIndex(hdr.AddOrFindStringId(name));
    }
}

NIFLY_API void* createNif(const char* targetGameName, const char* rootType, const char* rootName) 
/*
    Set up to create a new nif. (Not actually created until save.)
    rootType is the block type of root to create, usually "NiNode". May be omitted.
*/
{
    NIFLY_GUARD_BEGIN
    TargetGame targetGame = StrToTargetGame(targetGameName);
    NifFile* workNif = new NifFile();
    std::string rootNameStr = rootName;
    SetNifVersionWrap(workNif, targetGame, rootType, rootNameStr);
    return workNif;
    NIFLY_GUARD_END(nullptr)
}

void writeSkinBoneWeights(NifFile* nif, BSTriShape* shape) {
/*
    Write the bone weights from the BSTriShape vert data to the NiSkinData bone data.
*/
    NiHeader* hdr = &nif->GetHeader();
    NiSkinInstance* skin = hdr->GetBlock<NiSkinInstance>(shape->SkinInstanceRef());
    if (!skin) return;

    NiSkinData* skinData = hdr->GetBlock<NiSkinData>(skin->dataRef);
    if (!skinData) return;

    // Clear all the bone vertex weights ready for populating.
    for (unsigned int i = 0; i < skin->boneRefs.GetSize(); i++) 
        skinData->bones[i].vertexWeights.clear();

    // Write the bone weights to the right vertexWeights list
    for (uint16_t vid = 0; vid < shape->GetNumVertices(); vid++) {
        auto& vertex = shape->vertData[vid];
        for (size_t i = 0; i < 4; i++) {
            if (vertex.weights[i] != 0.0f) {
                int boneIndex = vertex.weightBones[i];
                SkinWeight sw;
                sw.index = vid;
                sw.weight = vertex.weights[i];
                skinData->bones[boneIndex].vertexWeights.push_back(sw);
            }
        }
    }

    // Set the numVertices fields correctly.
    for (unsigned int i = 0; i < skin->boneRefs.GetSize(); i++)
        skinData->bones[i].numVertices = uint16_t(skinData->bones[i].vertexWeights.size());
}

NIFLY_API int saveNif(void* the_nif, const char8_t* filename) {
    NIFLY_GUARD_BEGIN
    /*
        Write the nif out to a file.
        Returns 0 on success.
        */
    NifFile* nif = static_cast<NifFile*>(the_nif);

    for (auto& shape : nif->GetShapes())
    {
        auto bsTriShape = dynamic_cast<BSTriShape*>(shape);
        if (bsTriShape) writeSkinBoneWeights(nif, bsTriShape);

        nif->UpdateSkinPartitions(shape);
        shape->UpdateBounds();
        UpdateShapeSkinBoneBounds(nif, shape);
    }
    
    nif->GetHeader().SetExportInfo("Created with pyNifly");

    return nif->Save(std::filesystem::path(filename));
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


/* ********************* NODE HANDLING ********************* */

NIFLY_API int getNodeCount(void* theNif)
/* Return the number of NiNodes in the nif. Anything not a subclass 
of NiNode doesn't count.*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    return int(nif->GetNodes().size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void getNodes(void* theNif, void** buf)
/* 
* Return all NiNodes in the nif. Includes the root node. Note NiShapes
* are not NiNodes.
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    std::vector<nifly::NiNode*> nodes = nif->GetNodes();
    for (int i = 0; i < nodes.size(); i++)
        buf[i] = nodes[i];
    NIFLY_GUARD_END_VOID
}

NIFLY_API int getBlockID(void* nifref, void* blk) 
/* Given a pointer to a block, return its ID. */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiObject* obj = static_cast<NiObject*>(blk);
    return hdr->GetBlockID(obj);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getBlockname(void* nifref, int blockID, char* buf, int buflen) 
/*
    Return the blockname of the given NiObject.
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiObject* theNode = hdr->GetBlock<NiObject>(blockID);

    if (theNode)
        return copy_out(buf, buflen, theNode->GetBlockName());
    return copy_out(buf, buflen, "");
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getNodeBlockname(void* node, char* buf, int buflen) 
/* Return the blockname of the given NiObject. */
{
    NIFLY_GUARD_BEGIN
    nifly::NiObject* theNode = static_cast<nifly::NiObject*>(node);
    return copy_out(buf, buflen, theNode->GetBlockName());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void getNode(void* nifref, void* node, NiNodeBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiNode* theNode = static_cast<nifly::NiNode*>(node);
    buf->ID = hdr->GetBlockID(theNode);
    buf->nameID = theNode->name.GetIndex();
    buf->controllerID = theNode->controllerRef.index;
    buf->extraDataCount = theNode->extraDataRefs.GetSize();
    buf->flags = theNode->flags;
    for (int i = 0; i < 3; i++) buf->translation[i] = theNode->transform.translation[i];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            buf->rotation[r][c] = theNode->transform.rotation[r][c];
    buf->scale = theNode->transform.scale;
    buf->collisionID = theNode->collisionRef.index;
    buf->childCount = theNode->childRefs.GetSize();
    buf->effectCount = theNode->effectRefs.GetSize();
    NIFLY_GUARD_END_VOID
}

int getNodeProperties(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiNodeBuf* buf = static_cast<NiNodeBuf*>(inbuf);
    nifly::NiNode* node = hdr->GetBlock<NiNode>(id); 

    CheckID(node);
    CheckBuf(buf, BUFFER_TYPES::NiNodeBufType, NiNodeBuf);

    getNode(nifref, node, buf);
    return 0;
}

int getBSValueNode(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiNodeBuf* nodebuf = static_cast<NiNodeBuf*>(inbuf);
    BSValueNodeBuf* buf = static_cast<BSValueNodeBuf*>(inbuf);
    nifly::BSValueNode* node = hdr->GetBlock<BSValueNode>(id);

    CheckID(node);
    CheckBuf(buf, BUFFER_TYPES::BSValueNodeBufType, BSValueNodeBuf);

    getNode(nifref, node, nodebuf);
	buf->value = node->value;
	buf->valueNodeFlags = static_cast<uint8_t>(node->valueFlags);
    return 0;
}

void setNode(NiNode* theNode, NiNodeBuf* buf) {
    theNode->name.SetIndex(buf->nameID);
    theNode->controllerRef.index = buf->controllerID;
    theNode->flags = buf->flags;
    for (int i = 0; i < 3; i++) theNode->transform.translation[i] = buf->translation[i];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            theNode->transform.rotation[r][c] = buf->rotation[r][c];
    theNode->transform.scale = buf->scale;
    theNode->collisionRef.index = buf->collisionID;
}

int setNodeByID(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiNodeBuf* buf = static_cast<NiNodeBuf*>(inbuf);
    nifly::NiNode* theNode = hdr->GetBlock<NiNode>(id);

    CheckID(theNode);
    CheckBuf(buf, BUFFER_TYPES::NiNodeBufType, NiNodeBuf);

    std::string nm = hdr->GetStringById(buf->nameID);
    theNode->name.get() = nm;
    theNode->controllerRef.index = buf->controllerID;
    theNode->flags = buf->flags;
    for (int i = 0; i < 3; i++) theNode->transform.translation[i] = buf->translation[i];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            theNode->transform.rotation[r][c] = buf->rotation[r][c];
    theNode->transform.scale = buf->scale;
    theNode->collisionRef.index = buf->collisionID;

    return 0;
}

NIFLY_API void* getNodeByID(void* theNif, uint32_t theID) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    NiHeader hdr = nif->GetHeader();
    nifly::NiObject* node = hdr.GetBlock<NiObject>(theID);
    return node;
    NIFLY_GUARD_END(nullptr)
}

// OBSOLETE
NIFLY_API int getNodeFlags(void* node) {
    NIFLY_GUARD_BEGIN
    nifly::NiNode* theNode = static_cast<nifly::NiNode*>(node);
    return theNode->flags;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// OBSOLETE
NIFLY_API void setNodeFlags(void* node, int theFlags) {
    NIFLY_GUARD_BEGIN
    nifly::NiNode* theNode = static_cast<nifly::NiNode*>(node);
    theNode->flags = theFlags;
    NIFLY_GUARD_END_VOID
}

NIFLY_API int getNodeName(void* node, char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    if (buflen > 0) buf[0] = '\0';
    std::string name;
    nifly::NiNode* theNode = static_cast<nifly::NiNode*>(node);
    if (theNode) 
        name = theNode->name.get();
    else {
        NiSequence* theSeq = static_cast<NiSequence*>(node);
        name = theNode->name.get();
    }

    if (name.length() == 0) return 0;

    copy_out(buf, buflen, name);

    return int(name.length());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void* getNodeParent(void* theNif, void* node) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiNode* theNode = static_cast<nifly::NiNode*>(node);
    return nif->GetParentNode(theNode);
    NIFLY_GUARD_END(nullptr)
}

NIFLY_API int getNodeChildren(void* nifRef, int nodeID, int buflen, int* buf)
/* Return the node's real children -- the entries of its "Children" array -- in
    NIF (declaration) order, skipping empty (NODEID_NONE) slots. Only the
    Children property is returned; collision, extra data, multibound and bone
    refs are reached via their own accessors. Returns the count of real children
    (which may exceed buflen; buf is filled up to buflen).
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifRef);
    NiHeader* hdr = &nif->GetHeader();
    NiNode* parent = hdr->GetBlock<NiNode>(nodeID);
    if (!parent) return 0;  // not a node (e.g. a shape) -> no node children

    int childCount = 0;
    for (uint32_t i = 0; i < parent->childRefs.GetSize(); i++) {
        uint32_t childID = parent->childRefs.GetBlockRef(i);
        if (childID == NIF_NPOS) continue;  // drop empty slots
        if (childCount < buflen) buf[childCount] = childID;
        childCount++;
    }

    return childCount;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void* addNode(void* f, const char* name, void* xf, void* parent) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(f);
    NiNode* parentNode = static_cast<NiNode*>(parent);
    MatTransform* xfptr = static_cast<MatTransform*>(xf);
    NiNode* theNode = nif->AddNode(name, *xfptr, parentNode);
    theNode->flags = 14; // Clear the no anim sync flag by default
    return theNode;
    NIFLY_GUARD_END(nullptr)
}

int createNode(void* f, const char* name, void* properties, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    NiNode* parentNode = hdr->GetBlock<NiNode>(parent);
    NiNodeBuf* buf = static_cast<NiNodeBuf*>(properties);

    CheckBuf(buf, BUFFER_TYPES::NiNodeBufType, NiNodeBuf);

    MatTransform xf;
    for (int i = 0; i < 3; i++) xf.translation[i] = buf->translation[i];
    for (int i = 0; i < 3; i++) 
        for (int j = 0; j < 3; j++) 
            xf.rotation[i][j] = buf->rotation[i][j];
    NiNode* theNode = nif->AddNode(name, xf, parentNode);
    theNode->flags = buf->flags;
    
    return hdr->GetBlockID(theNode);
}


int addBSValueNode(void* f, const char* name, void* properties, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    NiNode* parentNode = hdr->GetBlock<NiNode>(parent);
    BSValueNodeBuf* buf = static_cast<BSValueNodeBuf*>(properties);

    CheckBuf(buf, BUFFER_TYPES::BSValueNodeBufType, BSValueNodeBuf);

    MatTransform xf;
    for (int i = 0; i < 3; i++) xf.translation[i] = buf->translation[i];
    for (int i = 0; i < 3; i++) 
        for (int j = 0; j < 3; j++) 
            xf.rotation[i][j] = buf->rotation[i][j];

    auto theNode = std::make_unique<BSValueNode>();
    theNode->name.get() = name;
    theNode->SetTransformToParent(xf);
    theNode->flags = buf->flags; 
	theNode->value = buf->value;
	theNode->valueFlags = static_cast<BSValueNodeFlags>(buf->valueNodeFlags);
    uint32_t newNodeId = hdr->AddBlock(std::move(theNode));
    // No parent: under the root, as AddNode does for a NiNode.
    if (!parentNode) parentNode = nif->GetRootNode();
    if (parentNode) parentNode->childRefs.AddBlockRef(newNodeId);

	return newNodeId;
}


int getNiSwitchNode(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiNodeBuf* nodebuf = static_cast<NiNodeBuf*>(inbuf);
    NiSwitchNodeBuf* buf = static_cast<NiSwitchNodeBuf*>(inbuf);
    nifly::NiSwitchNode* node = hdr->GetBlock<NiSwitchNode>(id);

    CheckID(node);
    CheckBuf(buf, BUFFER_TYPES::NiSwitchNodeBufType, NiSwitchNodeBuf);

    getNode(nifref, node, nodebuf);
    // NiSwitchNode::flags shadows NiAVObject::flags; getNode read the base flags
    // via the NiNode* static type, so node->flags here is the switch flags.
    buf->switchFlags = static_cast<uint16_t>(node->flags);
    buf->switchActiveIndex = node->index;
    return 0;
}

int addNiSwitchNode(void* f, const char* name, void* properties, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    NiNode* parentNode = hdr->GetBlock<NiNode>(parent);
    NiSwitchNodeBuf* buf = static_cast<NiSwitchNodeBuf*>(properties);

    CheckBuf(buf, BUFFER_TYPES::NiSwitchNodeBufType, NiSwitchNodeBuf);

    MatTransform xf;
    for (int i = 0; i < 3; i++) xf.translation[i] = buf->translation[i];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            xf.rotation[i][j] = buf->rotation[i][j];

    auto theNode = std::make_unique<NiSwitchNode>();
    theNode->name.get() = name;
    theNode->SetTransformToParent(xf);
    theNode->NiAVObject::flags = buf->flags;                          // base AV flags
    theNode->flags = static_cast<NiSwitchFlags>(buf->switchFlags);    // switch flags (shadowing)
    theNode->index = buf->switchActiveIndex;
    uint32_t newNodeId = hdr->AddBlock(std::move(theNode));
    parentNode->childRefs.AddBlockRef(newNodeId);

    return newNodeId;
}


int getBSMultiBoundNode(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiNodeBuf* nodebuf = static_cast<NiNodeBuf*>(inbuf);
    BSMultiBoundNodeBuf* buf = static_cast<BSMultiBoundNodeBuf*>(inbuf);
    nifly::BSMultiBoundNode* node = hdr->GetBlock<BSMultiBoundNode>(id);

    CheckID(node);
    CheckBuf(buf, BUFFER_TYPES::BSMultiBoundNodeBufType, BSMultiBoundNodeBuf);

    getNode(nifref, node, nodebuf);
    buf->cullingMode = static_cast<uint32_t>(node->cullingMode);
    buf->multiBoundID = node->multiBoundRef.index;
    return 0;
}

int addBSMultiBoundNode(void* f, const char* name, void* properties, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    NiNode* parentNode = hdr->GetBlock<NiNode>(parent);
    BSMultiBoundNodeBuf* buf = static_cast<BSMultiBoundNodeBuf*>(properties);

    CheckBuf(buf, BUFFER_TYPES::BSMultiBoundNodeBufType, BSMultiBoundNodeBuf);

    MatTransform xf;
    for (int i = 0; i < 3; i++) xf.translation[i] = buf->translation[i];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            xf.rotation[i][j] = buf->rotation[i][j];

    auto theNode = std::make_unique<BSMultiBoundNode>();
    theNode->name.get() = name;
    theNode->SetTransformToParent(xf);
    theNode->flags = buf->flags;
    theNode->cullingMode = static_cast<BSCPCullingType>(buf->cullingMode);
    theNode->multiBoundRef.index = buf->multiBoundID;
    uint32_t newNodeId = hdr->AddBlock(std::move(theNode));
    parentNode->childRefs.AddBlockRef(newNodeId);

    return newNodeId;
}


int getBSMultiBound(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSMultiBoundBuf* buf = static_cast<BSMultiBoundBuf*>(inbuf);
    nifly::BSMultiBound* b = hdr->GetBlock<BSMultiBound>(id);

    CheckID(b);
    CheckBuf(buf, BUFFER_TYPES::BSMultiBoundBufType, BSMultiBoundBuf);

    buf->ID = id;
    buf->dataID = b->dataRef.index;
    return 0;
}

int addBSMultiBound(void* f, const char* name, void* properties, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    BSMultiBoundBuf* buf = static_cast<BSMultiBoundBuf*>(properties);

    CheckBuf(buf, BUFFER_TYPES::BSMultiBoundBufType, BSMultiBoundBuf);

    // BSMultiBound is referenced (via the node's multiBoundRef), not a child --
    // parent is ignored; the referrer links it by the returned id.
    auto b = std::make_unique<BSMultiBound>();
    b->dataRef.index = buf->dataID;
    return hdr->AddBlock(std::move(b));
}


int getBSMultiBoundOBB(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSMultiBoundOBBBuf* buf = static_cast<BSMultiBoundOBBBuf*>(inbuf);
    nifly::BSMultiBoundOBB* b = hdr->GetBlock<BSMultiBoundOBB>(id);

    CheckID(b);
    CheckBuf(buf, BUFFER_TYPES::BSMultiBoundOBBBufType, BSMultiBoundOBBBuf);

    buf->ID = id;
    for (int i = 0; i < 3; i++) {
        buf->center[i] = b->center[i];
        buf->size[i] = b->size[i];
    }
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            buf->rotation[r][c] = b->rotation[r][c];
    return 0;
}

int addBSMultiBoundOBB(void* f, const char* name, void* properties, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    BSMultiBoundOBBBuf* buf = static_cast<BSMultiBoundOBBBuf*>(properties);

    CheckBuf(buf, BUFFER_TYPES::BSMultiBoundOBBBufType, BSMultiBoundOBBBuf);

    // Referenced (via BSMultiBound's dataRef), not a child -- parent ignored.
    auto b = std::make_unique<BSMultiBoundOBB>();
    for (int i = 0; i < 3; i++) {
        b->center[i] = buf->center[i];
        b->size[i] = buf->size[i];
    }
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            b->rotation[r][c] = buf->rotation[r][c];
    return hdr->AddBlock(std::move(b));
}


/* BSTreeNode Bones1/Bones2 are variable-length node-pointer arrays, accessed via
   a Len+Data getter (which=1 or 2). The node itself reads/writes as a plain
   NiNode; these handle the two bone arrays. */
NIFLY_API int getBSTreeNodeBones(void* nifref, uint32_t id, int which,
                                 uint32_t* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSTreeNode* node = hdr->GetBlock<BSTreeNode>(id);
    if (!node) return 0;
    NiBlockRefArray<NiNode>& arr = (which == 1) ? node->bones1 : node->bones2;
    int n = 0;
    for (uint32_t i = 0; i < arr.GetSize(); i++) {
        uint32_t bid = arr.GetBlockRef(i);
        if (bid == NIF_NPOS) continue;
        if (buf && n < buflen) buf[n] = bid;
        n++;
    }
    return n;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void setBSTreeNodeBones(void* nifref, uint32_t id, int which,
                                  uint32_t* ids, int count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSTreeNode* node = hdr->GetBlock<BSTreeNode>(id);
    if (!node) return;
    NiBlockRefArray<NiNode>& arr = (which == 1) ? node->bones1 : node->bones2;
    arr.Clear();
    for (int i = 0; i < count; i++) arr.AddBlockRef(ids[i]);
    NIFLY_GUARD_END_VOID
}

/* Replace a node's Children array with exactly the given ids, in order. Used to
   enforce NiSwitchNode child ordering (skinned branch first) on export. */
NIFLY_API void setNodeChildren(void* nifref, int nodeID, int* ids, int count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiNode* node = hdr->GetBlock<NiNode>(nodeID);
    if (!node) return;
    node->childRefs.Clear();
    for (int i = 0; i < count; i++) node->childRefs.AddBlockRef(ids[i]);
    NIFLY_GUARD_END_VOID
}


int assignControllerSequence(void* f, uint32_t id, void* b) {
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    NiControllerSequenceBuf* buf = static_cast<NiControllerSequenceBuf*>(b);
    NiControllerSequence* cs = hdr->GetBlock< NiControllerSequence>(id);

    CheckID(cs);

    CheckBuf(buf, BUFFER_TYPES::NiControllerSequenceBufType, NiControllerSequenceBuf);

    cs->arrayGrowBy = buf->arrayGrowBy;
    cs->weight = buf->weight;
    if (buf->textKeyID != NIF_NPOS) cs->textKeyRef.index = buf->textKeyID;
    cs->cycleType = CycleType(buf->cycleType);
    cs->frequency = buf->frequency;
    cs->startTime = buf->startTime;
    cs->stopTime = buf->stopTime;
    cs->accumRootName.SetIndex(buf->accumRootNameID);
    cs->accumRootName.get() = hdr->GetStringById(buf->accumRootNameID);
    if (buf->animNotesID != NIF_NPOS) cs->animNotesRef.index = buf->animNotesID;
    if (buf->managerID != NIF_NPOS) cs->managerRef.index = buf->managerID;

    return 0;
}

NIFLY_API void* findNodeByName(void* theNif, const char* nodeName) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    return nif->FindBlockByName<NiObjectNET>(nodeName);
    NIFLY_GUARD_END(nullptr)
}

NIFLY_API int findBlockByName(void* theNif, const char* nodeName) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    NiHeader hdr = nif->GetHeader();
    NiObjectNET* theBlock = nif->FindBlockByName<NiObjectNET>(nodeName);
    return nif->GetBlockID(theBlock);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int findNodesByType(void* nifRef, void* parentRef, const char* blockname, int buflen, void** buf)
/* Return nodes in the nif by blockname.
    parent = Parent node; only direct children will be found.
    blockname = block name of desired children.
    buflen = length of buffer in uint32s. 
    buf = buffer to write with node IDs of found nodes. 
*/ 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifRef);
    NiHeader hdr = nif->GetHeader();
    NiNode* parent = static_cast<NiNode*>(parentRef);
    
    std::set<nifly::NiRef*> children;
    parent->GetChildRefs(children);

    int i = 0;
    int childCount = 0;
    std::string s = blockname;
    for (auto& child: children) {
        auto ch = hdr.GetBlock<NiObject>(child);
        if (ch && ch->GetBlockName() == s) {
            childCount++;
            if (i < buflen) buf[i++] = hdr.GetBlock<NiObject>(child);
        }
    }

    if (childCount == 0) {
        niflydll::LogWriteMf("Could not find block of type " + s);
    }

    return childCount;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getMaxStringLen(void* nifref) 
/* Return the max length of any string in the nif. Enables callers to allocate big enough
buffers conveniently.
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    int m = 0;
    for (unsigned int i = 0; i < hdr.GetStringCount(); i++)
        m = std::max(m, int(hdr.GetStringById(i).length()));
    return m;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getString(void* nifref, int strid, int buflen, char* buf) 
/* Return a string from the NIF given its ID. Returns its length. */ 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    
    return copy_out(buf, buflen, hdr->GetStringById(strid));
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int addString(void* nifref, const char* buf) 
/* Add a string to the nif. */ 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();

    return hdr->AddOrFindStringId(buf);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


/* ********************* SHAPE MANAGEMENT ********************** */

int NIFLY_API getAllShapeNames(void* f, char* buf, int len) {
    NIFLY_GUARD_BEGIN
    NifFile* theNif = static_cast<NifFile*>(f);
    std::vector<std::string> names = theNif->GetShapeNames();
    std::string s = "";
    for (auto& sn : names) {
        if (s.length() > 0) s += "\n";
        s += sn;
    }
    copy_out(buf, len, s);

    return int(names.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getShapeName(void* theShape, char* buf, int len) {
    NIFLY_GUARD_BEGIN
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    std::string name = shape->name.get();
    copy_out(buf, len, name);
    return int(name.length());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int NIFLY_API loadShapeNames(const char* filename, char* buf, int len) {
    NIFLY_GUARD_BEGIN
    NifFile* theNif = new NifFile(std::filesystem::path(filename));
    std::vector<std::string> names = theNif->GetShapeNames();
    std::string s = "";
    for (auto& sn : names) {
        if (s.length() > 0) s += "\n";
        s += sn;
    }
    copy_out(buf, len, s);

    theNif->Clear();
    delete theNif;
    return int(names.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int NIFLY_API getShapes(void* f, void** buf, int len, int start) {
    NIFLY_GUARD_BEGIN
    NifFile* theNif = static_cast<NifFile*>(f);
    std::vector<nifly::NiShape*> shapes = theNif->GetShapes();
    for (int i=start, j=0; (j < len) && (i < shapes.size()); i++)
        buf[j++] = shapes[i];
    return int(shapes.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

void getShape(void* nifref, NiShape* theShape, NiShapeBuf* buf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();

    buf->ID = getBlockID(nifref, theShape);
    buf->nameID = theShape->name.GetIndex();
    buf->controllerID = theShape->controllerRef.index;
    buf->extraDataCount = theShape->extraDataRefs.GetSize();
    buf->flags = theShape->flags;
    for (int i = 0; i < 3; i++) buf->translation[i] = theShape->transform.translation[i];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            buf->rotation[r][c] = theShape->transform.rotation[r][c];
    buf->scale = theShape->transform.scale;
    buf->propertyCount = theShape->propertyRefs.GetSize();
    buf->collisionID = theShape->collisionRef.index;
    buf->hasVertices = theShape->HasVertices();
    buf->hasNormals = theShape->HasNormals();
    buf->hasVertexColors = theShape->HasVertexColors();
    buf->hasUV = theShape->HasUVs();
    for (int i=0; i < 3; i++) buf->boundingSphereCenter[i] = theShape->GetBounds().center[i];
    buf->boundingSphereRadius = theShape->GetBounds().radius;
    buf->vertexCount = theShape->GetNumVertices();
    buf->triangleCount = theShape->GetNumTriangles();
    buf->skinInstanceID = theShape->SkinInstanceRef()->index;
    buf->shaderPropertyID = theShape->ShaderPropertyRef()->index;
    buf->alphaPropertyID = theShape->AlphaPropertyRef()->index;

    BSTriShape* ts = static_cast<BSTriShape*>(theShape);
    if (ts) {
        buf->hasFullPrecision = ts->IsFullPrecision();
        // vertexDesc is stored in an odd way and doesn't allow access to the full flags value.
        // So get them bit by bit. 
        // This dups other fields like hasFullPrecision, which could be removed at some point.
        buf->vertexDesc = (ts->vertexDesc.HasFlag(VF_VERTEX)? VF_VERTEX : 0)
            | (ts->vertexDesc.HasFlag(VF_UV) ? VF_UV : 0)
            | (ts->vertexDesc.HasFlag(VF_UV_2) ? VF_UV_2 : 0)
            | (ts->vertexDesc.HasFlag(VF_NORMAL) ? VF_NORMAL : 0)
            | (ts->vertexDesc.HasFlag(VF_TANGENT) ? VF_TANGENT : 0)
            | (ts->vertexDesc.HasFlag(VF_COLORS) ? VF_COLORS : 0)
            | (ts->vertexDesc.HasFlag(VF_SKINNED) ? VF_SKINNED : 0)
            | (ts->vertexDesc.HasFlag(VF_LANDDATA) ? VF_LANDDATA : 0)
            | (ts->vertexDesc.HasFlag(VF_EYEDATA) ? VF_EYEDATA : 0)
            | (ts->vertexDesc.HasFlag(VF_FULLPREC) ? VF_FULLPREC: 0)
            ;
    }
}

int getNiShape(void* nifref, uint32_t id, void* buf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiShapeBuf* b = static_cast<NiShapeBuf*>(buf);
    nifly::NiShape* node = hdr->GetBlock<NiShape>(id);

    CheckID(node);

    if (b->bufSize != sizeof(NiShapeBuf)) {
        niflydll::LogWrite("ERROR: NiShapeBuf buffer wrong size.");
        return 2;
    }

    getShape(nifref, node, b);

    // Nifly doesn't always properly return the shader in ShaderPropertyRefs, so 
    // go hunt it on our own.
    if (b->shaderPropertyID == NIF_NPOS) {
        for (auto& p : node->propertyRefs) {
            if (hdr->GetBlock<BSShaderProperty>(p.index)) {
                b->shaderPropertyID = p.index;
                break;
            }
        }
    }

    if (hdr->GetBlock<BSMeshLODTriShape>(id)) {
        b->bufType = BSMeshLODTriShapeBufType; 
        return 0;
    }
    if (hdr->GetBlock<BSSubIndexTriShape>(id)) {
        b->bufType = BSSubIndexTriShapeBufType;
        return 0;
    }
    if (hdr->GetBlock<BSDynamicTriShape>(id)) {
        b->bufType = BSDynamicTriShapeBufType; 
        return 0;
    }
    if (hdr->GetBlock<BSTriShape>(id)) {
        b->bufType = BSTriShapeBufType;
        return 0;
    }
    if (hdr->GetBlock<NiTriStrips>(id)) {
        b->bufType = NiTriStripsBufType;
        return 0;
    }
    if (hdr->GetBlock<NiTriShape>(id)) {
        b->bufType = NiTriShapeBufType;
        return 0;
    }

    return 0;
}

int getBSMeshLODTriShape(void* nifref, uint32_t id, void* buf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiShapeBuf* shapebuf = static_cast<NiShapeBuf*>(buf);
    BSMeshLODTriShapeBuf* meshShapeBuf = static_cast<BSMeshLODTriShapeBuf*>(buf);
    nifly::BSMeshLODTriShape* node = hdr->GetBlock<BSMeshLODTriShape>(id);

    CheckID(node);
    CheckBuf(shapebuf, BUFFER_TYPES::BSMeshLODTriShapeBufType, BSMeshLODTriShapeBuf);

    getShape(nifref, node, shapebuf);
    meshShapeBuf->lodSize0 = node->lodSize0;
    meshShapeBuf->lodSize1 = node->lodSize1;
    meshShapeBuf->lodSize2 = node->lodSize2;

    return 0;
}

int getBSLODTriShape(void* nifref, uint32_t id, void* buf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiShapeBuf* shapebuf = static_cast<NiShapeBuf*>(buf);
    BSLODTriShapeBuf* meshShapeBuf = static_cast<BSLODTriShapeBuf*>(buf);
    nifly::BSLODTriShape* node = hdr->GetBlock<BSLODTriShape>(id);

    CheckID(node);
    CheckBuf(shapebuf, BUFFER_TYPES::BSLODTriShapeBufType, BSLODTriShapeBuf);

    getShape(nifref, node, shapebuf);
    meshShapeBuf->level0 = node->level0;
    meshShapeBuf->level1 = node->level1;
    meshShapeBuf->level2 = node->level2;

    return 0;
}

NIFLY_API int getShapeBlockName(void* theShape, char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    return copy_out(buf, buflen, shape->GetBlockName());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getVertsForShape(void* theNif, void* theShape, Vector3* buf, int len, int start)
/*
    Get a shape's verts.
    buf, len = buffer that receives triples. len is length of buffer in floats. 
    start = vertex index to start with.
    Returns number of verts in the nif.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    std::vector<nifly::Vector3> verts;

    // BSDynamicTriShape stores vert data in a different array from the BSTriShape. Normally vert
    // data gets read correctly, but not if the shape is skinned (which it really shouldn't be). 
    // So get the verts ourselves in that case.
    nifly::BSDynamicTriShape* dts = static_cast<nifly::BSDynamicTriShape*>(theShape);
    if (dts && strcmp(shape->GetBlockName(), "BSDynamicTriShape") == 0) {
        verts.resize(dts->dynamicData.size());
        for (int i = start, j = 0; i < verts.size() && j < len; i++, j+=3) {
            buf[i].x = dts->dynamicData[i].x;
            buf[i].y = dts->dynamicData[i].y;
            buf[i].z = dts->dynamicData[i].z;
        }
    }
    else {
        nif->GetVertsForShape(shape, verts);
        for (int i = start, j = 0; i < verts.size() && j < len; i++, j += 3)
            buf[i] = verts.at(i);
    }

    return int(verts.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getNormalsForShape(void* theNif, void* theShape, Vector3* buf, int len, int start)
/*
    Get a shape's normals.
    buf, len = buffer that receives triples. len is length of buffer in floats.
    start = normal index to start with.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    const std::vector<nifly::Vector3>* norms;
    norms = nif->GetNormalsForShape(shape);
    if (norms) {
        for (int i = start, j = 0; j < len && i < norms->size(); i++, j += 3)
            buf[i] = norms->at(i);
        return int(norms->size());
    }
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getTriangles(void* theNif, void* theShape, Triangle* buf, int len, int start)
/*
    Get a shape's tris.
    buf, len = buffer that receives triples. len is length of buffer in uint16's.
    start = tri index to start with.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    std::vector<nifly::Triangle> shapeTris;
    shape->GetTriangles(shapeTris);
    for (int i = start, j = 0; j < len && i < shapeTris.size(); i++, j += 3)
        buf[i] = shapeTris.at(i);

    return int(shapeTris.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getUVs(void* theNif, void* theShape, Vector2* buf, int len, int start)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    const std::vector<nifly::Vector2>* uv = nif->GetUvsForShape(shape);
    for (int i = start, j = 0; j < len && i < uv->size(); i++, j += 2) 
        buf[i] = uv->at(i);

    return int(uv->size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int setShapeFromBuf(NifFile* nif, NiShape* theShape, NiShapeBuf* buf)
/* Set the properties of the NiShape (or subclass) according to the given buffer. */
{
    NiHeader* hdr = &nif->GetHeader();
    std::string nm = hdr->GetStringById(buf->nameID);
    theShape->name.get() = nm;
    theShape->controllerRef.index = buf->controllerID;
    theShape->flags = buf->flags;
    for (int i = 0; i < 3; i++) theShape->transform.translation[i] = buf->translation[i];
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            theShape->transform.rotation[r][c] = buf->rotation[r][c];
    theShape->transform.scale = buf->scale;
    theShape->collisionRef.index = buf->collisionID;

    // dynamic_cast, NOT static_cast: this must be null for non-BSTriShape shapes
    // (NiTriShape, BSGeometry). A static_cast is never null and writing ts->vertexDesc
    // through it corrupts a BSGeometry's mesh data (its layout has no vertexDesc there).
    BSTriShape* ts = dynamic_cast<BSTriShape*>(theShape);
    if (ts) {
        if (buf->hasFullPrecision) ts->SetFullPrecision(true);

        // Handle the vertex flags which aren't dealt with elsewhere
        if (buf->vertexDesc & VF_EYEDATA) ts->vertexDesc.SetFlag(VF_EYEDATA); else ts->vertexDesc.RemoveFlag(VF_EYEDATA);
        if (buf->vertexDesc & VF_LANDDATA) ts->vertexDesc.SetFlag(VF_LANDDATA); else ts->vertexDesc.RemoveFlag(VF_LANDDATA);
    }

    if (buf->bufType == BSMeshLODTriShapeBufType) {
        BSMeshLODTriShape* meshShape = static_cast<BSMeshLODTriShape*>(theShape);
        BSMeshLODTriShapeBuf* meshBuf = static_cast<BSMeshLODTriShapeBuf*>(buf);
        meshShape->lodSize0 = meshBuf->lodSize0;
        meshShape->lodSize1 = meshBuf->lodSize1;
        meshShape->lodSize2 = meshBuf->lodSize2;
    }
    else if (buf->bufType == BSLODTriShapeBufType) {
        BSLODTriShape* lodShape = static_cast<BSLODTriShape*>(theShape);
        BSLODTriShapeBuf* lodBuf = static_cast<BSLODTriShapeBuf*>(buf);
        lodShape->level0 = lodBuf->level0;
        lodShape->level1 = lodBuf->level1;
        lodShape->level2 = lodBuf->level2;
    }

    return 0;
}

int setNiShape(void* nifref, uint32_t id, void* inbuf)
/* Set the properties of the NiShape (or subclass) according to the given buffer. */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiShapeBuf* buf = static_cast<NiShapeBuf*>(inbuf);
    NiShape* theShape = hdr->GetBlock<NiShape>(id);

    CheckID(theShape);
    CheckBuf6(buf,
        BUFFER_TYPES::NiShapeBufType,
        BUFFER_TYPES::BSMeshLODTriShapeBufType,
        BUFFER_TYPES::BSDynamicTriShapeBufType,
        BUFFER_TYPES::BSTriShapeBufType,
        BUFFER_TYPES::NiTriShapeBufType,
        BUFFER_TYPES::BSLODTriShapeBufType,
        NiShapeBuf);

    setShapeFromBuf(nif, theShape, buf);

    return 0;
}

NIFLY_API void* createNifShapeFromData(void* parentNif,
    const char* shapeName,
    void* buffer,
    const Vector3* verts,
    const Vector2* uv_points,
    const Vector3* norms,
    const Triangle* tris, 
    void* parentRef)
    /* Create nif shape from the given data
    * buffer = shape properties. bufType defines the type of block to create.
    * verts = (float x, float y float z), ... 
    * uv_points = (float u, float v), matching 1-1 with the verts list
    * norms = (float, float, float) matching 1-1 with the verts list. May be null.
    * vertCount = number of verts in verts list (and uv pairs and normals in those lists)
    * tris = (uint16, uiint16, uint16) indices into the vertex list
    * triCount = # of tris in the tris list (buffer is 3x as long)
    * parentRef = Node to be parent of the new shape. Root if omitted.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(parentNif);
    NiShapeBuf* buf = static_cast<NiShapeBuf*>(buffer);
    std::vector<Vector3> v;
    std::vector<Triangle> t;
    std::vector<Vector2> uv;
    std::vector<Vector3> n;

    for (long i = 0; i < long(buf->vertexCount); i++) {
        Vector3 thisv = verts[i];
        v.push_back(thisv);

        Vector2 thisuv = uv_points[i];
        uv.push_back(thisuv);

        if (norms) {
            Vector3 thisnorm = norms[i];
            n.push_back(thisnorm);
        };
    }
    for (long i = 0; i < long(buf->triangleCount); i++) {
        Triangle thist = tris[i];
        t.push_back(thist);
    }

    NiNode* parent = nullptr;
    if (parentRef) parent = static_cast<NiNode*>(parentRef);

    NiShape* newShape = PyniflyCreateShape(nif, shapeName,
            buf, &v, &t, &uv, &n, parent);

    // Make sure we don't lose the shape name.
	buf->nameID = nif->GetHeader().AddOrFindStringId(shapeName);
    setShapeFromBuf(nif, newShape, buf);

    return newShape;
    NIFLY_GUARD_END(nullptr)
}


/* ********************* TRANSFORMS AND SKINNING ********************* */

NIFLY_API bool getShapeGlobalToSkin(void* nifRef, void* shapeRef, MatTransform* xform) 
/* Return the global-to-skin transform (on NiSkinData), if it exists. 
    FO4 meshes do not have this transform.
    Returns true if the transform exists.
    V9 warning: the call on the skin returned the inverse of this.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifRef);
    bool skinXfFound = nif->GetShapeTransformGlobalToSkin(static_cast<NiShape*>(shapeRef), *xform);
    if (!skinXfFound) {
        // Calculate the transform if it's not stored in the nif
        std::vector<MatTransform> eachXformGlobalToSkin;
        MatTransform boneXf;
        
    }
    return skinXfFound;
    NIFLY_GUARD_END(false)
}

NIFLY_API void calcShapeGlobalToSkin(void* nifRef, void* shapeRef, MatTransform* xform) 
/*  Calculate the global-to-skin transform from the skin-to-bone transforms. 
    The calculation assumes the bone nodes are in vanilla position.

    NOTE This duplicates NifFile::CalcShapeTransformGLobalToSkin() -- but this averages all the transform
    whereas the NifFile version just returns the first it finds, which is probably fine TBH.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifRef);
    NiShape* shape = static_cast<NiShape*>(shapeRef);
    std::vector<MatTransform> eachXformGlobalToSkin;
    std::vector<int> idList;
    std::string bonename;

    xform->Clear();

    nif->GetShapeBoneIDList(shape, idList);
    int i = 0;
    for (auto& id: idList) {
        MatTransform thisXF, xformBoneToGlobal, xformSkinToBone;

        auto node = nif->GetHeader().GetBlock<NiNode>(id);
        if (!node) continue;
        bonename = node->name.get();
        
        // #### LOOKS LIKE A BUG ### - should be global transform, not to-parent
        //### xformBoneToGlobal = node->GetTransformToParent();
        xformBoneToGlobal = node->GetTransformToParent();
        NiNode* parent = nif->GetParentNode(node);
        while (parent) {
            xformBoneToGlobal = parent->GetTransformToParent().ComposeTransforms(xformBoneToGlobal);
            parent = nif->GetParentNode(parent);
        }

        if (nif->GetShapeTransformSkinToBone(shape, i, xformSkinToBone)) {
            thisXF = xformBoneToGlobal.ComposeTransforms(xformSkinToBone).InverseTransform();
            eachXformGlobalToSkin.push_back(thisXF);
        }
        i++;
    }
    if (!eachXformGlobalToSkin.empty())
        *xform = CalcMedianMatTransform(eachXformGlobalToSkin);
    NIFLY_GUARD_END_VOID
}

NIFLY_API int hasSkinInstance(void* shapeRef) {
    NIFLY_GUARD_BEGIN
    return static_cast<NiShape*>(shapeRef)->HasSkinInstance()? 1: 0;
    NIFLY_GUARD_END(0)
}

NIFLY_API bool getShapeSkinToBone(void* nifPtr, void* shapePtr, const char* boneName, MatTransform& buf)
/* Return the skin-to-bone transform for the given bone in the given shape*/
{
    NIFLY_GUARD_BEGIN
    //MatTransform xf;
    bool hasXform = static_cast<NifFile*>(nifPtr)->GetShapeTransformSkinToBone(
        static_cast<NiShape*>(shapePtr),
        std::string(boneName),
        buf);
    //if (hasXform) XformToBuffer(buf, xf);
    return hasXform;
    NIFLY_GUARD_END(false)
}

NIFLY_API bool getShapeSkinToBoneByIndex(void* nifPtr, void* shapePtr, int boneIndex, MatTransform& buf)
/* Return the skin-to-bone transform for the bone at the given INDEX in the given shape.

    Starfield (BSGeometry/BSSkinBoneData) stores bind transforms indexed by position and has no
    NiNode boneRefs, so the name-based GetBoneID walk returns NIF_NPOS and getShapeSkinToBone fails.
    This index-based accessor reads BSSkinBoneData directly. Returns false if no such bone.

    SCALE: nifly applies havokScale (69.969) to BSGeometry VERTEX positions on load
    (Geometry.cpp) but BSSkinBoneData::Sync reads the bind transform's translation RAW (metric).
    So the raw bind translation is ~70x too small relative to the (already-scaled) verts. We scale
    the translation here so PyNifly sees the bind in the same game-unit space as the verts — the
    same "SSE-sized positions for free" the vertex path already provides. Export must divide back
    by havokScale, exactly as the vertex path does. Only the translation is a length; rotation and
    scale are unit-invariant. Constant mirrors nifly Geometry.hpp:547 (havokScale = 69.969f). */
{
    NIFLY_GUARD_BEGIN
    const float havokScale = 69.969f;
    bool found = static_cast<NifFile*>(nifPtr)->GetShapeTransformSkinToBone(
        static_cast<NiShape*>(shapePtr),
        static_cast<uint32_t>(boneIndex),
        buf);
    if (found) {
        buf.translation.x *= havokScale;
        buf.translation.y *= havokScale;
        buf.translation.z *= havokScale;
    }
    return found;
    NIFLY_GUARD_END(false)
}

NIFLY_API void setShapeSkinToBone(void* nifPtr, void* shapePtr, const char* boneName, const MatTransform& buf)
/* 
    Set the skin-to-bone transform for the given bone in the given shape.

    Note the bone has to exist in the shape already. 
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifPtr);
    NiShape* shape = static_cast<NiShape*>(shapePtr);
    NiHeader hdr = nif->GetHeader();
    uint32_t boneID = shape->GetBoneID(hdr, boneName);

    if (boneID != NIF_NPOS)
        nif->SetShapeTransformSkinToBone(shape, boneID, buf);
    NIFLY_GUARD_END_VOID
}

// OBSOLETE (used in tests)
NIFLY_API void getNodeTransform(void* theNode, MatTransform* buf) {
    NIFLY_GUARD_BEGIN
    nifly::NiNode* node = static_cast<nifly::NiNode*>(theNode);
    *buf = node->GetTransformToParent();
    NIFLY_GUARD_END_VOID
}

NIFLY_API int getNodeTransformToGlobal(void* nifref, const char* nodeName, MatTransform* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    return nif->GetNodeTransformToGlobal(nodeName, *buf)? 1 : 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void skinShape(void* nif, void* shapeRef)
{
    NIFLY_GUARD_BEGIN
    static_cast<NifFile*>(nif)->CreateSkinning(static_cast<nifly::NiShape*>(shapeRef));
    NIFLY_GUARD_END_VOID
}

NIFLY_API int demoteSkinInstance(void* nifref, void* shaperef)
/* Replace a BSDismemberSkinInstance with a plain NiSkinInstance on the given shape.
   Returns 0 on success, non-zero if the shape doesn't have a BSDismemberSkinInstance.
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader& hdr = nif->GetHeader();
    NiShape* shape = static_cast<NiShape*>(shaperef);

    auto bsdSkinInst = hdr.GetBlock<BSDismemberSkinInstance>(shape->SkinInstanceRef());
    if (!bsdSkinInst)
        return 1;

    auto newSkinInst = std::make_unique<NiSkinInstance>();
    *newSkinInst = *static_cast<NiSkinInstance*>(bsdSkinInst);

    hdr.ReplaceBlock(shape->SkinInstanceRef()->index, std::move(newSkinInst));
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void setShapeGlobalToSkin(void* nifref, void* shaperef, MatTransform* xformBuf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<nifly::NifFile*>(nifref);
    NiShape* shape = static_cast<nifly::NiShape*>(shaperef);
    nif->SetShapeTransformGlobalToSkin(shape, *xformBuf);
    NIFLY_GUARD_END_VOID
}

NIFLY_API void setTransform(void* theShape, MatTransform* buf) {
    NIFLY_GUARD_BEGIN
    NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    shape->SetTransformToParent(*buf);
    NIFLY_GUARD_END_VOID
}


/* ************************* BONES AND WEIGHTS ************************* */

NIFLY_API int getShapeBoneCount(void* theNif, void* theShape) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    std::vector<int> bonelist;
    return nif->GetShapeBoneIDList(shape, bonelist);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getShapeBoneIDs(void* theNif, void* theShape, int* buf, int bufsize) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    std::vector<int> bonelist;
    nif->GetShapeBoneIDList(shape, bonelist);
    for (int i = 0; i < bufsize && i < bonelist.size(); i++)
        buf[i] = bonelist[i];
    return int(bonelist.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getShapeBoneNames(void* theNif, void* theShape, char* buf, int buflen) 
/* Returns a list of bone names the shape uses. List is separated by \n characters.
* buf = buffer to receive the list
* buflen = length of the buffer in chars
* returns actual length written to buf
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    std::vector<std::string> names;
    nif->GetShapeBoneList(shape, names);

    std::string s = "";
    for (auto& sn : names) {
        if (s.length() > 0) s += "\n";
        s += sn;
    }
    copy_out(buf, buflen, s);

    return(int(s.length()));
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getShapeBoneWeightsCount(void* theNif, void* theShape, int boneIndex) {
    NIFLY_GUARD_BEGIN
    /* Get the count of bone weights associated with the given bone. */
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);

    std::unordered_map<uint16_t, float> boneWeights;
    return nif->GetShapeBoneWeights(shape, boneIndex, boneWeights);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getShapeBoneWeights(void* theNif, void* theShape, int boneIndex,
                                  struct VertexWeightPair* buf, int buflen) {
    NIFLY_GUARD_BEGIN
/* Get the bone weights associated with the given bone for the given shape.
* On BSTriShapes, the weights come from the NiSkinPartition not the NiSkinData.
    boneIndex = index of bone in the list of bones associated with this shape 
    buf = Buffer to hold <vertex index, weight> for every vertex weighted to this bone.
    returns number of bones
*/
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);

    std::unordered_map<uint16_t, float> boneWeights;
    int numWeights = nif->GetShapeBoneWeights(shape, boneIndex, boneWeights);

    int j = 0;
    for (const auto& [key, value] : boneWeights) {
        if (j >= buflen) break;
        buf[j].vertex = key;
        buf[j++].weight = value;
    }

    return numWeights;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getShapeSkinWeights(void* theNif, void* theShape, int boneIndex,
                                  struct BoneWeight* buf, int buflen) {
    NIFLY_GUARD_BEGIN
/* 
* Get all the weights associated with the given bone on the given shape. This comes from
* the NiSkinData block. Bone is referenced by index within the shape.
*/
    NifFile* nif = static_cast<NifFile*>(theNif);
    NiHeader* hdr = &nif->GetHeader();
    NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    NiSkinInstance* skin = hdr->GetBlock<NiSkinInstance>(shape->SkinInstanceRef());
    NiSkinData* skinData = hdr->GetBlock<NiSkinData>(skin->dataRef);

    if (!skinData->hasVertWeights) return 0;
    if (boneIndex < 0 || boneIndex >= skinData->bones.size()) return 0;

    NiSkinData::BoneData* bd = &skinData->bones[boneIndex];
    int i = 0;
    for (auto &sw: bd->vertexWeights) {
        if (i >= buflen) break;
        buf[i].bone_index = sw.index;
        buf[i].weight = sw.weight;
        i++;
    }
    return int(bd->vertexWeights.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void addAllBonesToShape(void* nifref, void* shaperef, int boneCount, int* boneIDs)
/* 
*   Add the list of bones referenced by ID to the given shape. Any existing bones and transforms
*   are removed.
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiShape* shape = static_cast<NiShape*>(shaperef);

    std::vector<int> ids;
    for (int i = 0; i < boneCount; i++) {
        ids.push_back(boneIDs[i]);
    }
    nif->SetShapeBoneIDList(shape, ids);
    NIFLY_GUARD_END_VOID
}


NIFLY_API void* addBoneToNifShape(void* nifref, void* shaperef, const char* boneName,
    MatTransform* xformToParent, const char* parentName)
/*  Add a bone to a shape, adding a node for it if needed. 
* 
*   NOTE this call removes any skin/bone data--skin-to-bone transform and bone weights.
*   Add all bones to the shape first, then set skin-bone attributes.
* 
*   A NiNode is created for the bone if it doesn't already exist.
* 
*   xformToParent = Transform of the bone node must be present if the bone node doesn't yet exist.
*   parentName is the parent for the new bone; it must exist if given. May be null. 
*   Returns the handle of the NiNode representing the bone.
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiShape* shape = static_cast<NiShape*>(shaperef);

    // Add a node for the bone if not already there
    NiNode* node = nif->FindBlockByName<NiNode>(boneName);
    if (!node) {
        NiNode* pnode = nullptr;
        if (parentName) pnode = nif->FindBlockByName<NiNode>(parentName);
        node = nif->AddNode(boneName, *xformToParent, pnode);
        node->flags = 14;
    }

    std::vector<int> boneIDs;
    nif->GetShapeBoneIDList(shape, boneIDs);
    int boneIndex = uint32_t(boneIDs.size());
    boneIDs.push_back(hdr.GetBlockID(node));
    nif->SetShapeBoneIDList(shape, boneIDs);

    nif->SetShapeBoneTransform(shape, boneIndex, *xformToParent);

    return node;
    NIFLY_GUARD_END(nullptr)
}

NIFLY_API void setShapeBoneWeights(void* nifref, void* shaperef, const char* boneName,
    VertexWeightPair* vertWeightsIn, int vertWeightLen) 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiShape* shape = static_cast<NiShape*>(shaperef);
    bool isFO = hdr.GetVersion().IsFO4() || nif->GetHeader().GetVersion().IsFO76();
    int boneID = shape->GetBoneID(hdr, boneName);
    
    // Bone must have been added to skin already
    if (boneID == NIF_NPOS) {
        return;
    }

    auto bsTriShape = dynamic_cast<BSTriShape*>(shape);
    if (bsTriShape) {
        for (int i = 0; i < std::min(vertWeightLen, int(bsTriShape->vertData.size())); i++) {
            auto& vertex = bsTriShape->vertData[vertWeightsIn[i].vertex];
            bool found = false;
            for (int j = 0; j < 4 && !found; j++) {
                if (vertex.weightBones[j] == boneID) {
                    vertex.weights[j] = vertWeightsIn[i].weight;
                    found = true;
                }
            }
            if (!found) {
                int minIndex = 0;
                float minWeight = 1.0;
                for (int j = 0; j < 4; j++) {
                    if (vertex.weights[j] < minWeight) {
                        minWeight = vertex.weights[j];
                        minIndex = j;
                    }
                };
                if (minWeight < vertWeightsIn[i].weight) {
                    vertex.weights[minIndex] = vertWeightsIn[i].weight;
                    vertex.weightBones[minIndex] = boneID;
                }
            }
        }
    }
    else {
        std::unordered_map<uint16_t, float> vertWeights;
        for (int i = 0; i < vertWeightLen; i++) {
            vertWeights[vertWeightsIn[i].vertex] = vertWeightsIn[i].weight;
        }
        nif->SetShapeBoneWeights(shape->name.get(), boneID, vertWeights);
    }
    NIFLY_GUARD_END_VOID
}

NIFLY_API void setShapeBoneIDList(void* theFile, void* shapeRef, int* boneIDList, int listLen)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theFile);
    NiShape* shape = static_cast<nifly::NiShape*>(shapeRef);
    std::vector<int> bids;
    for (int i = 0; i < listLen; i++) {
        bids.push_back(boneIDList[i]);
    }
    nif->SetShapeBoneIDList(shape, bids);
    NIFLY_GUARD_END_VOID
}


/* ************************** SHADERS ************************** */

NIFLY_API int getShaderTextureSlot(void* nifref, void* shaperef, int slotIndex, char* buf, int buflen) 
/*
* Return the filepath associated with the requested texture slot. 
* For BSEffectShaderProperty the slots are: 
*   0 = source texture
*   1 = normal map
*   2 = <not used>
*   3 = greyscale
*   4 = environment map
*   5 = environment mask
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NiShader* shader = nif->GetShader(shape);
    NiHeader hdr = nif->GetHeader();

    std::string texture;

    if (!shader) return 0;

    uint32_t val = nif->GetTextureSlot(shape, texture, slotIndex);

    if (buflen > 0) buf[0] = '\0';
    if (val == 0) return 0;

    // (Was buf[texture.size()] = 0, which wrote past a too-small buffer.)
    return copy_out(buf, buflen, texture);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};

int getNiShader(void* nifref, uint32_t id, void* buffer)
/*
    Get attributes for one of the NiShader types. These all use the same size buffer
    and the buffer type is set to reflect the actual shader type found, so the 
    caller doesn't need to know what kind of shader there is.
    Return value: 0 = success, 1 = no shader, or not a BSLightingShaderProperty
*/
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSShaderProperty* bssh;
    BSLightingShaderProperty* bslsp;
    BSEffectShaderProperty* bsesp;
    BSShaderPPLightingProperty* bspp;
    NiShaderBuf* buf = static_cast<NiShaderBuf*>(buffer);

    if (id == NIF_NPOS) {
        // No shader block, just return defaults
        bsesp = new BSEffectShaderProperty();
        bslsp = new BSLightingShaderProperty();
        bspp = new BSShaderPPLightingProperty();
        bssh = bslsp;
    }
    else
    {
        CheckBuf4(buf,
            BUFFER_TYPES::NiShaderBufType,
            BUFFER_TYPES::BSLightingShaderPropertyBufType,
            BUFFER_TYPES::BSEffectShaderPropertyBufType,
            BUFFER_TYPES::BSShaderPPLightingPropertyBufType,
            NiShaderBuf);

        bssh = hdr->GetBlock<BSShaderProperty>(id);
        CheckID(bssh);
        bslsp = hdr->GetBlock<BSLightingShaderProperty>(id);
        bsesp = hdr->GetBlock<BSEffectShaderProperty>(id);
        bspp = hdr->GetBlock<BSShaderPPLightingProperty>(id);
    };

    buf->nameID = bssh->name.GetIndex();
    buf->bBSLightingShaderProperty = bssh->bBSLightingShaderProperty;
    buf->bslspShaderType = bssh->bslspShaderType;
    buf->controllerID = bssh->controllerRef.index;
    buf->extraDataCount = bssh->extraDataRefs.GetSize();

    buf->shaderFlags = 1;  // nifly upstream removed BSShaderProperty::shaderFlags (legacy uint16); field kept for buffer ABI, defaulted to old value
    buf->Shader_Type = bssh->GetShaderType();
    buf->Shader_Flags_1 = bssh->shaderFlags1;
    buf->Shader_Flags_2 = bssh->shaderFlags2;
    buf->Env_Map_Scale = bssh->GetEnvironmentMapScale();
    buf->numSF1 = bssh->numSF1;
    buf->numSF2 = bssh->numSF2;
    buf->UV_Offset_U = bssh->GetUVOffset().u;
    buf->UV_Offset_V = bssh->GetUVOffset().v;
    buf->UV_Scale_U = bssh->GetUVScale().u;
    buf->UV_Scale_V = bssh->GetUVScale().v;

    if (bslsp) {
        buf->bufType = BUFFER_TYPES::BSLightingShaderPropertyBufType;
        buf->textureSetID = bslsp->TextureSetRef()->index;
        for (int i = 0; i < 3; i++) buf->Emissive_Color[i] = bslsp->emissiveColor[i];
        buf->Emissive_Mult = bslsp->emissiveMultiple;
        buf->rootMaterialNameID = bslsp->rootMaterialName.GetIndex();
        buf->textureClampMode = bslsp->textureClampMode;
        buf->Alpha = bslsp->alpha;
        buf->Refraction_Str = bslsp->refractionStrength;
        buf->Glossiness = bslsp->glossiness;
        for (int i = 0; i < 3; i++) buf->specularColor[i] = bslsp->specularColor[i];
        buf->Spec_Str = bslsp->specularStrength;
        buf->Soft_Lighting = bslsp->softlighting;
        buf->Rim_Light_Power = bslsp->rimlightPower;
        buf->subsurfaceRolloff = bslsp->subsurfaceRolloff;
        buf->rimlightPower2 = bslsp->rimlightPower2;
        buf->backlightPower = bslsp->backlightPower;
        buf->grayscaleToPaletteScale = bslsp->grayscaleToPaletteScale;
        buf->fresnelPower = bslsp->fresnelPower;
        buf->wetnessSpecScale = bslsp->wetnessSpecScale;
        buf->wetnessSpecPower = bslsp->wetnessSpecPower;
        buf->wetnessMinVar = bslsp->wetnessMinVar;
        buf->wetnessEnvmapScale = bslsp->wetnessEnvmapScale;
        buf->wetnessFresnelPower = bslsp->wetnessFresnelPower;
        buf->wetnessMetalness = bslsp->wetnessMetalness;
        buf->lumEmittance = bslsp->lumEmittance;
        buf->exposureOffset = bslsp->exposureOffset;
        buf->finalExposureMin = bslsp->finalExposureMin;
        buf->finalExposureMax = bslsp->finalExposureMax;
        buf->doTranslucency = bslsp->doTranslucency;
        buf->subsurfaceColor[0] = bslsp->subsurfaceColor.r;
        buf->subsurfaceColor[1] = bslsp->subsurfaceColor.g;
        buf->subsurfaceColor[2] = bslsp->subsurfaceColor.b;
        buf->transmissiveScale = bslsp->transmissiveScale;
        buf->turbulence = bslsp->turbulence;
        buf->thickObject = bslsp->thickObject;
        buf->mixAlbedo = bslsp->mixAlbedo;
        buf->hasTextureArrays = bslsp->hasTextureArrays;
        buf->numTextureArrays = bslsp->numTextureArrays;
        buf->useSSR = bslsp->useSSR;
        buf->wetnessUseSSR = bslsp->wetnessUseSSR;
        for (int i = 0; i < 3; i++) buf->skinTintColor[i] = bslsp->skinTintColor[i];
        buf->Skin_Tint_Alpha = bslsp->skinTintAlpha;
        for (int i = 0; i < 3; i++) buf->hairTintColor[i] = bslsp->hairTintColor[i];
        buf->maxPasses = bslsp->maxPasses;
        buf->scale = bslsp->scale;
        buf->parallaxInnerLayerThickness = bslsp->parallaxInnerLayerThickness;
        buf->parallaxRefractionScale = bslsp->parallaxRefractionScale;
        buf->parallaxInnerLayerTextureScale[0] = bslsp->parallaxInnerLayerTextureScale.u;
        buf->parallaxInnerLayerTextureScale[1] = bslsp->parallaxInnerLayerTextureScale.v;
        buf->parallaxEnvmapStrength = bslsp->parallaxEnvmapStrength;
        buf->sparkleParameters[0] = bslsp->sparkleParameters.r;
        buf->sparkleParameters[1] = bslsp->sparkleParameters.g;
        buf->sparkleParameters[2] = bslsp->sparkleParameters.b;
        buf->sparkleParameters[3] = bslsp->sparkleParameters.a;
        buf->eyeCubemapScale = bslsp->eyeCubemapScale;
        for (int i = 0; i < 3; i++) buf->eyeLeftReflectionCenter[i] = bslsp->eyeLeftReflectionCenter[i];
        for (int i = 0; i < 3; i++) buf->eyeRightReflectionCenter[i] = bslsp->eyeRightReflectionCenter[i];
    };
    if (bsesp) {
        buf->bufType = BUFFER_TYPES::BSEffectShaderPropertyBufType;
        copy_out(buf->sourceTexture, sizeof(buf->sourceTexture), bsesp->sourceTexture.get());
        buf->Emissive_Mult = bsesp->GetEmissiveMultiple();
        buf->Emissive_Color[0] = bsesp->GetEmissiveColor().r;
        buf->Emissive_Color[1] = bsesp->GetEmissiveColor().g;
        buf->Emissive_Color[2] = bsesp->GetEmissiveColor().b;
        buf->Emissive_Color[3] = bsesp->GetEmissiveColor().a;
        buf->textureClampMode = bsesp->textureClampMode & 0x0FF;
        buf->lightingInfluence = (bsesp->textureClampMode >> 8) & 0x0FF;
        buf->envMapMinLOD = (bsesp->textureClampMode >> 16) & 0x0FF;
        buf->falloffStartAngle = bsesp->falloffStartAngle;
        buf->falloffStopAngle = bsesp->falloffStopAngle;
        buf->falloffStartOpacity = bsesp->falloffStartOpacity;
        buf->falloffStopOpacity = bsesp->falloffStopOpacity;
        buf->refractionPower = bsesp->refractionPower;
        buf->baseColor[0] = bsesp->baseColor.r;
        buf->baseColor[1] = bsesp->baseColor.g;
        buf->baseColor[2] = bsesp->baseColor.b;
        buf->baseColor[3] = bsesp->baseColor.a;
        buf->baseColorScale = bsesp->baseColorScale;
        buf->softFalloffDepth = bsesp->softFalloffDepth;
        copy_out(buf->greyscaleTexture, sizeof(buf->greyscaleTexture), bsesp->greyscaleTexture.get());
        copy_out(buf->envMapTexture, sizeof(buf->envMapTexture), bsesp->envMapTexture.get());
        copy_out(buf->normalTexture, sizeof(buf->normalTexture), bsesp->normalTexture.get());
        copy_out(buf->envMaskTexture, sizeof(buf->envMaskTexture), bsesp->envMaskTexture.get());
        buf->envMapScale = bsesp->envMapScale;
        buf->emittanceColor[0] = bsesp->emittanceColor.r;
        buf->emittanceColor[1] = bsesp->emittanceColor.g;
        buf->emittanceColor[2] = bsesp->emittanceColor.b;
        buf->lumEmittance = bsesp->lumEmittance;
        buf->exposureOffset = bsesp->exposureOffset;
        buf->finalExposureMin = bsesp->finalExposureMin;
        buf->finalExposureMax = bsesp->finalExposureMax;
        copy_out(buf->emitGradientTexture, sizeof(buf->emitGradientTexture), bsesp->emitGradientTexture.get());
    };
    if (bspp) {
        buf->bufType = BUFFER_TYPES::BSShaderPPLightingPropertyBufType;
        buf->refractionStrength = bspp->refractionStrength;
        buf->refractionFirePeriod = bspp->refractionFirePeriod;
        buf->parallaxMaxPasses = bspp->parallaxMaxPasses;
        buf->parallaxScale = bspp->parallaxScale;
        buf->emissiveColor[0] = bspp->emissiveColor.r;
        buf->emissiveColor[1] = bspp->emissiveColor.g;
        buf->emissiveColor[2] = bspp->emissiveColor.b;
        buf->emissiveColor[3] = bspp->emissiveColor.a;
    };

    return 0;
};

int getNiAlphaProperty(void* nifref, uint32_t id, void* buffer) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiAlphaPropertyBuf* bufptr = static_cast<NiAlphaPropertyBuf*>(buffer);
    NiAlphaProperty* alph = hdr->GetBlock<NiAlphaProperty>(id);

    CheckID(alph);
    CheckBuf(bufptr, BUFFER_TYPES::NiAlphaPropertyBufType, NiAlphaPropertyBuf);

    bufptr->nameID = alph->name.GetIndex();
    bufptr->controllerID = alph->controllerRef.index;
    bufptr->extraDataCount = alph->extraDataRefs.GetSize();
    bufptr->flags = alph->flags;
    bufptr->threshold = alph->threshold;
    return 0;
}

int setNiAlphaProperty(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiAlphaPropertyBuf* bufptr = static_cast<NiAlphaPropertyBuf*>(buffer);
    
    CheckBuf(bufptr, BUFFER_TYPES::NiAlphaPropertyBufType, NiAlphaPropertyBuf);
    auto alphaProp = std::make_unique<NiAlphaProperty>();
    alphaProp->controllerRef.index = bufptr->controllerID;
    alphaProp->flags = bufptr->flags;
    alphaProp->threshold = bufptr->threshold;

    int alpha_id;
    if (parent != NIF_NPOS) {
        // NiAlphaProperty* alphablock = hdr->GetBlock<NiAlphaProperty>(alpha_id);
        NiShape* shape = hdr->GetBlock<NiShape>(parent);
        nif->AssignAlphaProperty(shape, std::move(alphaProp));
        alpha_id = shape->AlphaPropertyRef()->index;
    }
    else
        alpha_id = hdr->AddBlock(std::move(alphaProp));

    return alpha_id;
}

NIFLY_API void setShaderTextureSlot(void* nifref, void* shaperef, int slotIndex, const char* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);

    std::string texture = buf;

    nif->SetTextureSlot(shape, texture, slotIndex);
    NIFLY_GUARD_END_VOID
}

int copyNiShader(NifFile* nif, BSShaderProperty* bssh, const char* name, NiShaderBuf* buf) {
    /* Set the properties of an existing shader. */
    NiHeader* hdr = &nif->GetHeader();

    BSLightingShaderProperty* bslsp = dynamic_cast<BSLightingShaderProperty*>(bssh);
    BSEffectShaderProperty* bsesp = dynamic_cast<BSEffectShaderProperty*>(bssh);
    BSShaderPPLightingProperty* bspp = dynamic_cast<BSShaderPPLightingProperty*>(bssh);

    if (name) bssh->name.get() = name;
    bssh->bBSLightingShaderProperty = buf->bBSLightingShaderProperty;
    // For Skyrim/SE/FO4 BSLightingShaderProperty, the user-visible "Shader Type"
    // (BSLightingShaderType enum) is bslspShaderType. Drive it from buf->Shader_Type
    // — the single user-facing field — so a stale buf->bslspShaderType never wins.
    bssh->bslspShaderType = buf->Shader_Type;
    bssh->controllerRef.index = buf->controllerID;

    // bssh->shaderFlags removed upstream (legacy uint16 field deleted) — nothing to write; SLSF words are shaderFlags1/2 below
    bssh->shaderType = BSShaderType(buf->Shader_Type);
    bssh->shaderFlags1 = buf->Shader_Flags_1;
    bssh->shaderFlags2 = buf->Shader_Flags_2;
    bssh->environmentMapScale = buf->Env_Map_Scale;
    bssh->numSF1 = buf->numSF1;
    bssh->numSF2 = buf->numSF2;
    bssh->uvOffset.u = buf->UV_Offset_U;
    bssh->uvOffset.v = buf->UV_Offset_V;
    bssh->uvScale.u = buf->UV_Scale_U;
    bssh->uvScale.v = buf->UV_Scale_V;

    if (bslsp) {
        for (int i=0; i < 3; i++) bslsp->emissiveColor[i] = buf->Emissive_Color[i];
        bslsp->emissiveMultiple = buf->Emissive_Mult;
        bslsp->rootMaterialName = hdr->GetStringById(buf->rootMaterialNameID);
        bslsp->textureClampMode = TexClampMode(buf->textureClampMode);  // upstream made textureClampMode a strongly-typed enum
        bslsp->alpha = buf->Alpha;
        bslsp->refractionStrength = buf->Refraction_Str;
        bslsp->glossiness = buf->Glossiness;
        for (int i = 0; i < 3; i++) bslsp->specularColor[i] = buf->specularColor[i];
        bslsp->specularStrength = buf->Spec_Str;
        bslsp->softlighting = buf->Soft_Lighting;
        bslsp->rimlightPower = buf->Rim_Light_Power;
        bslsp->subsurfaceRolloff = buf->subsurfaceRolloff;
        bslsp->rimlightPower2 = buf->rimlightPower2;
        bslsp->backlightPower = buf->backlightPower;
        bslsp->grayscaleToPaletteScale = buf->grayscaleToPaletteScale;
        bslsp->fresnelPower = buf->fresnelPower;
        bslsp->wetnessSpecScale = buf->wetnessSpecScale;
        bslsp->wetnessSpecPower = buf->wetnessSpecPower;
        bslsp->wetnessMinVar = buf->wetnessMinVar;
        bslsp->wetnessEnvmapScale = buf->wetnessEnvmapScale;
        bslsp->wetnessFresnelPower = buf->wetnessFresnelPower;
        bslsp->wetnessMetalness = buf->wetnessMetalness;
        bslsp->lumEmittance = buf->lumEmittance;
        bslsp->exposureOffset = buf->exposureOffset;
        bslsp->finalExposureMin = buf->finalExposureMin;
        bslsp->finalExposureMax = buf->finalExposureMax;
        bslsp->doTranslucency = buf->doTranslucency;
        bslsp->subsurfaceColor.r = buf->subsurfaceColor[0];
        bslsp->subsurfaceColor.g = buf->subsurfaceColor[1];
        bslsp->subsurfaceColor.b = buf->subsurfaceColor[2];
        bslsp->transmissiveScale = buf->transmissiveScale;
        bslsp->turbulence = buf->turbulence;
        bslsp->thickObject = buf->thickObject;
        bslsp->mixAlbedo = buf->mixAlbedo;
        bslsp->hasTextureArrays = buf->hasTextureArrays;
        bslsp->numTextureArrays = buf->numTextureArrays;
        bslsp->useSSR = buf->useSSR;
        bslsp->wetnessUseSSR = buf->wetnessUseSSR;
        for (int i = 0; i < 3; i++) bslsp->skinTintColor[i] = buf->skinTintColor[i];
        bslsp->skinTintAlpha = buf->Skin_Tint_Alpha;
        for (int i = 0; i < 3; i++) bslsp->hairTintColor[i] = buf->hairTintColor[i];
        bslsp->maxPasses = buf->maxPasses;
        bslsp->scale = buf->scale;
        bslsp->parallaxInnerLayerThickness = buf->parallaxInnerLayerThickness;
        bslsp->parallaxRefractionScale = buf->parallaxRefractionScale;
        bslsp->parallaxInnerLayerTextureScale.u = buf->parallaxInnerLayerTextureScale[0];
        bslsp->parallaxInnerLayerTextureScale.v = buf->parallaxInnerLayerTextureScale[1];
        bslsp->parallaxEnvmapStrength = buf->parallaxEnvmapStrength;
        bslsp->sparkleParameters.r = buf->sparkleParameters[0];
        bslsp->sparkleParameters.g = buf->sparkleParameters[1];
        bslsp->sparkleParameters.b = buf->sparkleParameters[2];
        bslsp->sparkleParameters.a = buf->sparkleParameters[3];
        bslsp->eyeCubemapScale = buf->eyeCubemapScale;
        for (int i = 0; i < 3; i++) 
            bslsp->eyeLeftReflectionCenter[i] = buf->eyeLeftReflectionCenter[i];
        for (int i = 0; i < 3; i++) 
            bslsp->eyeRightReflectionCenter[i] = buf->eyeRightReflectionCenter[i];
    };

    if (bsesp) {
        Color4 c4;
        bsesp->sourceTexture = NiString(buf->sourceTexture);
        bsesp->SetEmissiveMultiple(buf->Emissive_Mult);
        c4.r = buf->Emissive_Color[0];
        c4.g = buf->Emissive_Color[1];
        c4.b = buf->Emissive_Color[2];
        c4.a = buf->Emissive_Color[3];
        bsesp->SetEmissiveColor(c4);
        bsesp->textureClampMode = 
            buf->textureClampMode 
            | ((buf->lightingInfluence << 8) & 0xFF00) 
            | ((buf->envMapMinLOD << 16) & 0xFF0000);
        bsesp->falloffStartAngle = buf->falloffStartAngle;
        bsesp->falloffStopAngle = buf->falloffStopAngle;
        bsesp->falloffStartOpacity = buf->falloffStartOpacity;
        bsesp->falloffStopOpacity = buf->falloffStopOpacity;
        bsesp->refractionPower = buf->refractionPower;
        bsesp->baseColor.r = buf->baseColor[0];
        bsesp->baseColor.g = buf->baseColor[1];
        bsesp->baseColor.b = buf->baseColor[2];
        bsesp->baseColor.a = buf->baseColor[3];
        bsesp->baseColorScale = buf->baseColorScale;
        bsesp->softFalloffDepth = buf->softFalloffDepth;
        bsesp->greyscaleTexture = NiString(buf->greyscaleTexture);
        bsesp->envMapTexture = NiString(buf->envMapTexture);
        bsesp->normalTexture = NiString(buf->normalTexture);
        bsesp->envMaskTexture = NiString(buf->envMaskTexture);
        bsesp->envMapScale = buf->envMapScale;
        bsesp->emittanceColor.r = buf->emittanceColor[0];
        bsesp->emittanceColor.g = buf->emittanceColor[1];
        bsesp->emittanceColor.b = buf->emittanceColor[2];
        bsesp->emitGradientTexture = NiString(buf->emitGradientTexture);
        bsesp->lumEmittance = buf->lumEmittance;
        bsesp->exposureOffset = buf->exposureOffset;
        bsesp->finalExposureMin = buf->finalExposureMin;
        bsesp->finalExposureMax = buf->finalExposureMax;
    };

    if (bspp) {
        bspp->refractionStrength = buf->refractionStrength;
        bspp->refractionFirePeriod = buf->refractionFirePeriod;
        bspp->parallaxMaxPasses = buf->parallaxMaxPasses;
        bspp->parallaxScale = buf->parallaxScale;
        bspp->emissiveColor.r = buf->emissiveColor[0];
        bspp->emissiveColor.g = buf->emissiveColor[1];
        bspp->emissiveColor.b = buf->emissiveColor[2];
        bspp->emissiveColor.a = buf->emissiveColor[3];
    };

    return 0;
};


int addNiShader(void* nifref, const char* name, void* buffer, uint32_t parent) {
    /* Create a shader for the shape "parent". Shaders must have a parent. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiShaderBuf* buf = static_cast<NiShaderBuf*>(buffer);
    NiShape* shape;
    NiShader* shader;
    NiTexturingProperty* txtProp;
    int new_id;

    if (parent == NIF_NPOS) return NIF_NPOS;
    shape = hdr->GetBlock<NiShape>(parent);
    shader = nif->GetShader(shape);
    txtProp = nif->GetTexturingProperty(shape);

    BSShaderProperty* bssh = dynamic_cast<BSShaderProperty*>(shader);
    BSLightingShaderProperty* bslsp = dynamic_cast<BSLightingShaderProperty*>(shader);
    BSEffectShaderProperty* bsesp = dynamic_cast<BSEffectShaderProperty*>(shader);
    BSShaderPPLightingProperty* bspp = dynamic_cast<BSShaderPPLightingProperty*>(shader);

    // Set the shader to the type the caller wants.
    new_id = NIF_NPOS;
    if (buf->bufType == BSLightingShaderPropertyBufType && !bslsp) {
        std::unique_ptr<BSLightingShaderProperty> sh = std::make_unique<BSLightingShaderProperty>();
        new_id = hdr->AddBlock(std::move(sh));
    }
    else if (buf->bufType == BSEffectShaderPropertyBufType && !bsesp) {
        std::unique_ptr<BSEffectShaderProperty> sh = std::make_unique<BSEffectShaderProperty>();
        new_id = hdr->AddBlock(std::move(sh));
    }
    else if (buf->bufType == BSShaderPPLightingPropertyBufType && !bspp) {
        std::unique_ptr<BSShaderPPLightingProperty> sh = std::make_unique<BSShaderPPLightingProperty>();
        new_id = hdr->AddBlock(std::move(sh));
    }
    if (new_id != NIF_NPOS) {
        shape->ShaderPropertyRef()->Clear();
        shape->ShaderPropertyRef()->index = new_id;
        shader = nif->GetShader(shape);
        bssh = dynamic_cast<BSShaderProperty*>(shader);
        bslsp = dynamic_cast<BSLightingShaderProperty*>(shader);
        bsesp = dynamic_cast<BSEffectShaderProperty*>(shader);
        bspp = dynamic_cast<BSShaderPPLightingProperty*>(shader);
        new_id = hdr->GetBlockID(shader);
    }
    else
        new_id = hdr->GetBlockID(bssh);

	copyNiShader(nif, bssh, name, buf);

    return new_id;
};


int setNiShader(void* nifref, uint32_t blockID, void* buffer) {
    /* Set properties for an existing shader. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();

    NiShaderBuf* buf = static_cast<NiShaderBuf*>(buffer);
    BSShaderProperty* bssh = hdr->GetBlock<BSShaderProperty>(blockID);

    CheckID(bssh);
    CheckBuf4(buf, 
        BUFFER_TYPES::NiShaderBufType,
        BUFFER_TYPES::BSLightingShaderPropertyBufType, 
        BUFFER_TYPES::BSEffectShaderPropertyBufType, 
        BUFFER_TYPES::BSShaderPPLightingPropertyBufType, 
        NiShaderBuf);

	return copyNiShader(nif, bssh, nullptr, buf);

};


/* ******************** SEGMENTS AND PARTITIONS ****************************** */

NIFLY_API int segmentCount(void* nifref, void* shaperef) {
    NIFLY_GUARD_BEGIN
    /*
        Return count of segments associated with the shape.
        If not FO4 nif or no segments returns 0
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NifSegmentationInfo segInfo;
    std::vector<int> triParts;
    if (nif->GetShapeSegments(shape, segInfo, triParts))
        return int(segInfo.segs.size());
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getSegmentFile(void* nifref, void* shaperef, char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /*
        Return segment file associated with the shape
        If not FO4 nif or no segments returns ''
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NifSegmentationInfo segInfo;
    std::vector<int> triParts;
    if (nif->GetShapeSegments(shape, segInfo, triParts)) {
        return copy_out(buf, buflen, segInfo.ssfFile);
    }
    else {
        if (buflen > 0) buf[0] = '\0';
        return 0;
    }
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getSegments(void* nifref, void* shaperef, int* segments, int segLen) {
    NIFLY_GUARD_BEGIN
    /*
        Return segments associated with a shape. Only for FO4-style nifs.
        segments -> (int ID, int count_of_subsegments)...
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NifSegmentationInfo segInfo;
    std::vector<int> indices;

    if (nif->GetShapeSegments(shape, segInfo, indices)) {
        for (int i = 0, j = 0; i < segLen * 2 && j < int(segInfo.segs.size()); j++) {
            segments[i++] = segInfo.segs[j].partID;
            segments[i++] = int(segInfo.segs[j].subs.size());
        }
        return int(segInfo.segs.size());
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getSubsegments(void* nifref, void* shaperef, int segID, uint32_t* segments, int segLen) {
    NIFLY_GUARD_BEGIN
    /*
        Return subsegments associated with a shape. Only for FO4-style nifs.
        segments -> (int ID, userSlotID, material)...
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NifSegmentationInfo segInfo;
    std::vector<int> indices;

    if (nif->GetShapeSegments(shape, segInfo, indices)) {
        for (auto& s: segInfo.segs) {
            if (s.partID == segID) {
                for (int i = 0, j = 0; i < segLen * 3 && j < int(s.subs.size()); j++) {
                    segments[i++] = s.subs[j].partID;
                    segments[i++] = s.subs[j].userSlotID;
                    segments[i++] = s.subs[j].material;
                }
                return int(s.subs.size());
            }
        }
        return 0;
    }
return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getSubsegmentCutOffsets(void* nifref, void* shaperef, int subsegID,
                                      float* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /*
        Return cut offsets (per-subsegment BSGeometryPerSegmentSharedData "extra data"
        floats) for the subsegment with the given partID. These are the slice-plane
        positions along the dismember bone that enable runtime dismemberment.

        Returns the number of cut offsets. Fills buf if non-null and buflen large
        enough. Pass buf=nullptr to query the count. Only for FO4-style nifs.
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NifSegmentationInfo segInfo;
    std::vector<int> indices;

    if (!nif->GetShapeSegments(shape, segInfo, indices)) return 0;

    for (auto& s : segInfo.segs) {
        for (auto& sub : s.subs) {
            if (sub.partID == subsegID) {
                int n = int(sub.extraData.size());
                if (buf) {
                    int copyN = (n < buflen) ? n : buflen;
                    for (int i = 0; i < copyN; i++) buf[i] = sub.extraData[i];
                }
                return n;
            }
        }
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getPartitions(void* nifref, void* shaperef, uint16_t* partitions, int partLen) {
    NIFLY_GUARD_BEGIN
    /*
        Return a list of partitions associated with the shape. Only for skyrim-style nifs.
        partitions = (uint16 flags, uint16 partID)... where partID is the body part ID
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NiVector<BSDismemberSkinInstance::PartitionInfo> partInfos;
    NifSegmentationInfo segInfo;
    std::vector<int> indices;

    GetPartitions(nif, shape, partInfos, indices);

    for (int i = 0, j = 0; i < partLen * 2 && j < int(partInfos.size()); j++) {
        partitions[i++] = partInfos[j].flags;
        partitions[i++] = partInfos[j].partID;
    }
    return int(partInfos.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getPartitionTris(void* nifref, void* shaperef, uint16_t* tris, int triLen) {
    NIFLY_GUARD_BEGIN
    /*
        Return a list of segment indices matching 1-1 with the shape's triangles.
        Used for both skyrim and fo4-style nifs
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NiVector<BSDismemberSkinInstance::PartitionInfo> partInfos;
    std::vector<int> indices;

    GetPartitions(nif, shape, partInfos, indices);

    for (int i = 0; i < triLen && i < int(indices.size()); i++) {
        tris[i] = indices[i];
    }
    return int(indices.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void setPartitions(void* nifref, void* shaperef,
    uint16_t* partData, int partDataLen,
    uint16_t* tris, int triLen)
    /* partData = (uint16 flags, uint16 partID)... where partID is the body part ID
    * partDataLen = length of the buffer in uint16s
    * tris = list of segment indices matching 1-1 with shape triangles
    * 
        >>Needs to be called AFTER bone weights are set
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    NiVector<BSDismemberSkinInstance::PartitionInfo> partInfos;
    std::vector<int> triParts;

    for (int i = 0; i < partDataLen*2; i += 2) {
        BSDismemberSkinInstance::PartitionInfo p;
        p.flags = static_cast<PartitionFlags>(partData[i]);
        p.partID = partData[i+1];
        partInfos.push_back(p);
    }

    for (int i = 0; i < triLen; i++) {
        triParts.push_back(tris[i]);
    }

    nif->SetShapePartitions(shape, partInfos, triParts, true);
    nif->UpdateSkinPartitions(shape);
    NIFLY_GUARD_END_VOID
}

NIFLY_API void setSegments(void* nifref, void* shaperef,
    uint16_t* segData, int segDataLen,
    uint32_t* subsegData, int subsegDataLen,
    uint16_t* tris, int triLen,
    const char* filename,
    uint32_t* cutCounts, int cutCountsLen,
    float* cutData, int cutDataLen)
    /*
    * Create segments and subsegments in the nif
    * segData = [part_id, ...] list of internal IDs for each segment
    * subsegData = [[part_id, parent_id, user_slot, material], ...]
    * tris = [part_id, ...] matches 1:1 with the shape's tris, indicates which subsegment
    *   it's a part of
    * filename = null-terminated filename
    * cutCounts = [count, ...] one entry per subsegment (same order as subsegData),
    *   giving how many cut-offset floats this subsegment owns. Pass nullptr/0 to
    *   write no cut offsets (backward-compatible default).
    * cutData = concatenated cut-offset floats; sliced into per-subsegment groups
    *   by cutCounts (sum(cutCounts) must equal cutDataLen).
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);

    try {
        NifSegmentationInfo inf;
        inf.ssfFile = filename;
        std::unordered_set<uint32_t> allParts;

        for (int i = 0; i < segDataLen; i++) {
            NifSegmentInfo* seg = new NifSegmentInfo();
            seg->partID = segData[i];
            inf.segs.push_back(*seg);
            allParts.insert(seg->partID);
        }

        int cutCursor = 0;  // index into cutData
        for (int i = 0, j = 0; i < subsegDataLen; i++) {
            NifSubSegmentInfo sseg;
            sseg.partID = subsegData[j++];
            uint32_t parentID = subsegData[j++];
            sseg.userSlotID = subsegData[j++];
            sseg.material = subsegData[j++];

            // Pull this subsegment's slice of cutData if the caller supplied any.
            if (cutCounts && i < cutCountsLen) {
                int n = int(cutCounts[i]);
                for (int k = 0; k < n && cutCursor < cutDataLen; k++)
                    sseg.extraData.push_back(cutData[cutCursor++]);
            }

            for (auto& seg : inf.segs) {
                if (seg.partID == parentID) {
                    seg.subs.push_back(sseg);
                    allParts.insert(sseg.partID);
                    break;
                }
            }
        }

        std::vector<int> triParts;
        for (int i = 0; i < triLen; i++) {
            // Checking for invalid segment references explicitly because the try/catch isn't working
            if (allParts.find(tris[i]) == allParts.end()) {
                niflydll::LogWrite("ERROR: Tri list references invalid segment, segments are not correct");
                return;
            }
            else
                triParts.push_back(tris[i]);
        }
        nif->SetShapeSegments(shape, inf, triParts);
        nif->UpdateSkinPartitions(shape);
    }
    catch (std::exception e) {
        niflydll::LogWrite("Error in setSegments, segments may not be correct");
    }
    NIFLY_GUARD_END_VOID
}

NIFLY_API int getPhysicsSystemDataLen(void* nifref, int blockID)
/* Return the length of binary data in a bhkPhysicsSystem block.
   Returns 0 if block not found or has no data.
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    bhkPhysicsSystem* physSys = hdr.GetBlock<bhkPhysicsSystem>(blockID);

    if (!physSys) {
        niflydll::LogWrite("getPhysicsSystemDataLen: Block not found or wrong type");
        return 0;
    }

    return int(physSys->data.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getPhysicsSystemData(void* nifref, int blockID, char* buf, int buflen)
/* Copy binary data from a bhkPhysicsSystem block into the provided buffer.
   blockID = block index of the bhkPhysicsSystem
   buf = buffer to receive the data
   buflen = size of buffer in bytes
   Returns number of bytes copied, or 0 if block not found
*/
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    bhkPhysicsSystem* physSys = hdr.GetBlock<bhkPhysicsSystem>(blockID);

    if (!physSys) {
        niflydll::LogWrite("getPhysicsSystemData: Block not found or wrong type");
        return 0;
    }

    if (!buf || buflen <= 0) {
        return 0;
    }

    uint32_t copySize = std::min(static_cast<uint32_t>(buflen), static_cast<uint32_t>(physSys->data.size()));
    if (copySize > 0) {
        memcpy(buf, physSys->data.data(), copySize);
    }

    return int(copySize);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int setPhysicsSystemData(void* nifref, int blockID, const char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /* Set binary data in a bhkPhysicsSystem block.
       blockID = block index of the bhkPhysicsSystem
       buf = buffer containing the data
       buflen = size of buffer in bytes
       Returns number of bytes set, or 0 if block not found or error
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkPhysicsSystem* physSys = hdr->GetBlock<bhkPhysicsSystem>(blockID);

    if (!physSys) {
        niflydll::LogWrite("setPhysicsSystemData: Block not found or wrong type");
        return 0;
    }

    if (!buf || buflen <= 0) {
        niflydll::LogWrite("setPhysicsSystemData: Invalid buffer or size");
        return 0;
    }

    try {
        physSys->data.clear();
        physSys->data.resize(buflen);
        memcpy(physSys->data.data(), buf, buflen);
        return buflen;
    }
    catch (const std::exception& e) {
        niflydll::LogWriteEf("setPhysicsSystemData: Exception - %s", e.what());
        return 0;
    }
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}
int setbhkNPCollisionObject(void* nifref, uint32_t blockID, void* buffer) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkNPCollisionObjectBuf* buf = static_cast<bhkNPCollisionObjectBuf*>(buffer);
    bhkNPCollisionObject* co = hdr->GetBlock<bhkNPCollisionObject>(blockID);

    CheckID(co);
    CheckBuf(buf, BUFFER_TYPES::bhkNPCollisionObjectBufType, bhkNPCollisionObjectBuf);

    co->targetRef.index = buf->targetID;
    co->flags = buf->flags;
    co->bodyRef.index = buf->dataID;  // In bhkNPCollisionObject, bodyRef points to bhkPhysicsSystem
    co->bodyID = buf->bodyID;

    return 0;
}

int addbhkNPCollisionObject(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkNPCollisionObjectBuf* buf = static_cast<bhkNPCollisionObjectBuf*>(buffer);
    uint32_t targetIndex = NIF_NPOS;

    CheckBuf(buf, BUFFER_TYPES::bhkNPCollisionObjectBufType, bhkNPCollisionObjectBuf);

    if (parent != NIF_NPOS) {
        targetIndex = parent;
    }
    else if (buf->targetID != NIF_NPOS) {
        targetIndex = buf->targetID;
    }
    else {
        targetIndex = 0;
    }

    auto c = std::make_unique<bhkNPCollisionObject>();
    c->targetRef.index = targetIndex;
    c->flags = buf->flags;
    c->bodyRef.index = buf->dataID;
    c->bodyID = buf->bodyID;

    uint32_t newid = hdr->AddBlock(std::move(c));

    if (targetIndex != NIF_NPOS) {
        NiNode* theTarget = hdr->GetBlock<NiNode>(targetIndex);
        if (theTarget) theTarget->collisionRef.index = newid;
    }

    return newid;
}

int getbhkPhysicsSystem(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkPhysicsSystemBuf* buf = static_cast<bhkPhysicsSystemBuf*>(inbuf);
    bhkPhysicsSystem* ps = hdr->GetBlock<bhkPhysicsSystem>(blockID);

    CheckID(ps);
    CheckBuf(buf, BUFFER_TYPES::bhkPhysicsSystemBufType, bhkPhysicsSystemBuf);

    buf->dataSize = ps->data.size();

    return 0;
}

int setbhkPhysicsSystem(void* nifref, uint32_t blockID, void* buffer) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkPhysicsSystemBuf* buf = static_cast<bhkPhysicsSystemBuf*>(buffer);
    bhkPhysicsSystem* ps = hdr->GetBlock<bhkPhysicsSystem>(blockID);

    CheckID(ps);
    CheckBuf(buf, BUFFER_TYPES::bhkPhysicsSystemBufType, bhkPhysicsSystemBuf);

    // Note: The actual binary data would be set separately using 
    // setPhysicsSystemData, not through this buffer

    return 0;
}

int addbhkPhysicsSystem(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkPhysicsSystemBuf* buf = static_cast<bhkPhysicsSystemBuf*>(buffer);

    CheckBuf(buf, BUFFER_TYPES::bhkPhysicsSystemBufType, bhkPhysicsSystemBuf);

    auto ps = std::make_unique<bhkPhysicsSystem>(buf->dataSize);

    uint32_t newid = hdr->AddBlock(std::move(ps));

    if (parent != NIF_NPOS) {
        bhkNPCollisionObject* co = hdr->GetBlock<bhkNPCollisionObject>(parent);
        if (co) co->bodyRef.index = newid;
    }

    return newid;
}


/* ************************ VERTEX COLORS AND ALPHA ********************* */

NIFLY_API int getColorsForShape(void* nifref, void* shaperef, Color4* colors, int colorLen) {
    NIFLY_GUARD_BEGIN
    /*
        Return vertex colors.
        colorLen = # of floats buffer can hold, has to be 4x number of colors
        Return value is # of colors, which is # of vertices.
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    const std::vector<Color4>* theColors = nif->GetColorsForShape(shape->name.get());
    for (int i = 0, j = 0; j < colorLen && i < theColors->size(); i++, j += 4)
        colors[i] = theColors->at(i);

    return int(theColors->size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void setColorsForShape(void* nifref, void* shaperef, Color4* colors, int colorLen) {
    NIFLY_GUARD_BEGIN
    /*
        Set vertex colors.
        colorLen = # of color values in the buf, must be same as # of vertices
    */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiShape* shape = static_cast<NiShape*>(shaperef);
    std::vector<Color4> theColors;
    for (int i = 0; i < colorLen; i++) {
        Color4 c = colors[i];
        theColors.push_back(c);
    }
    nif->SetColorsForShape(shape->name.get(), theColors);
    NIFLY_GUARD_END_VOID
}

/* ***************************** EXTRA DATA ***************************** */

const char* ClothExtraDataName = "Binary Data";
const int ClothExtraDataNameLen = 11;

int getClothExtraDataLen(void* nifref, void* shaperef, int idx, int* namelen, int* valuelen)
/* Treats the BSClothExtraData nodes in the nif like an array--idx indicates
    which to return (0-based).
    (Probably there can be only one per file but code allows for more)
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();

    NiAVObject* source = nullptr;
    if (shaperef)
        source = static_cast<NiAVObject*>(shaperef);
    else
        source = nif->GetRootNode();

    int i = idx;
    for (auto& extraData : source->extraDataRefs) {
        BSClothExtraData* clothData = hdr.GetBlock<BSClothExtraData>(extraData);
        if (clothData) {
            if (i == 0) {
                *valuelen = int(clothData->data.size());
                *namelen = ClothExtraDataNameLen;
                return 1;
            }
            else
                i--;
        }
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};

int getClothExtraData(void* nifref, void* shaperef, int idx, char* name, int namelen, char* buf, int buflen)
/* Treats the BSClothExtraData nodes in the nif like an array--idx indicates
    which to return (0-based).
    (Probably there can be only one per file but code allows for more)
    Returns 1 if the extra data was found at requested index
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();

    NiAVObject* source = nullptr;
    if (shaperef)
        source = static_cast<NiAVObject*>(shaperef);
    else
        source = nif->GetRootNode();

    int i = idx;
    for (auto& extraData : source->extraDataRefs) {
        BSClothExtraData* clothData = hdr.GetBlock<BSClothExtraData>(extraData);
        if (clothData) {
            if (i == 0) {
                for (uint32_t j = 0; j < (uint32_t) buflen && j < clothData->data.size(); j++) {
                    buf[j] = clothData->data[j];
                }
                copy_out(name, namelen, ClothExtraDataName);
                return 1;
            }
            else
                i--;
        }
    }
    return 0;
    NIFLY_GUARD_END(0)
};

void setClothExtraData(void* nifref, void* shaperef, char* name, char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiAVObject* target = nullptr;
    if (shaperef)
        target = static_cast<NiAVObject*>(shaperef);
    else
        target = nif->GetRootNode();

    if (target) {
        auto clothData = std::make_unique<BSClothExtraData>();
        for (int i = 0; i < buflen; i++) {
            clothData->data.push_back(buf[i]);
        }
        int id = nif->GetHeader().AddBlock(std::move(clothData));
        if (id != 0xFFFFFFFF) {
            target->extraDataRefs.AddBlockRef(id);
        }
    }
    NIFLY_GUARD_END_VOID
};

int getStringExtraDataLen(void* nifref, void* shaperef, int idx, int* namelen, int* valuelen)
/* Treats the NiStringExtraData nodes in the nif like an array--idx indicates
    which to return (0-based).
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();

    NiAVObject* source = nullptr;
    if (shaperef)
        source = static_cast<NiAVObject*>(shaperef);
    else
        source = nif->GetRootNode();

    int i = idx;
    for (auto& extraData : source->extraDataRefs) {
        NiStringExtraData* strData = hdr.GetBlock<NiStringExtraData>(extraData);
        if (strData) {
            if (i == 0) {
                *namelen = int(strData->name.get().size());
                *valuelen = int(strData->stringData.get().size());
                return 1;
            }
            else
                i--;
        }
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};

int getStringExtraData(void* nifref, void* shaperef, int idx, char* name, int namelen, char* buf, int buflen)
/* Treats the NiStringExtraData nodes in the nif like an array--idx indicates
    which to return (0-based).
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();

    NiAVObject* source = nullptr;
    if (shaperef)
        source = static_cast<NiAVObject*>(shaperef);
    else
        source = nif->GetRootNode();

    int i = idx;
    for (auto& extraData : source->extraDataRefs) {
        NiStringExtraData* strData = hdr.GetBlock<NiStringExtraData>(extraData);
        if (strData) {
            if (i == 0) {
                copy_out(name, namelen, strData->name.get());
                copy_out(buf, buflen, strData->stringData.get());
                return 1;
            }
            else
                i--;
        }
    }
    return 0;
    NIFLY_GUARD_END(0)
};

void setStringExtraData(void* nifref, void* shaperef, char* name, char* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiAVObject* target = nullptr;
    if (shaperef)
        target = static_cast<NiAVObject*>(shaperef);
    else
        target = nif->GetRootNode();
    
    if (target) {
        auto strdata = std::make_unique<NiStringExtraData>();
        strdata->name.get() = name;
        strdata->stringData.get() = buf;
        nif->AssignExtraData(target, std::move(strdata));
    }
    NIFLY_GUARD_END_VOID
};

int getBGExtraDataLen(void* nifref, void* shaperef, int idx, int* namelen, int* datalen)
/* Treats the NiBehaviorGraphExtraData nodes in the nif like an array--idx indicates
    which to return (0-based).
    Returns T/F depending on whether extra data exists
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();

    NiAVObject* source = nullptr;
    if (shaperef)
        source = static_cast<NiAVObject*>(shaperef);
    else
        source = nif->GetRootNode();

    int i = idx;
    for (auto& extraData : source->extraDataRefs) {
        BSBehaviorGraphExtraData* bgData = hdr.GetBlock<BSBehaviorGraphExtraData>(extraData);
        if (bgData) {
            if (i == 0) {
                *namelen = int(bgData->name.get().size());
                *datalen = int(bgData->behaviorGraphFile.get().size());
                return 1;
            }
            else
                i--;
        }
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};
int getBGExtraData(void* nifref, void* shaperef, int idx, char* name, int namelen, 
        char* buf, int buflen, uint16_t* ctrlBaseSkelP)
/* Treats the NiBehaviorGraphExtraData nodes in the nif like an array--idx indicates
    which to return (0-based).
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();

    NiAVObject* source = nullptr;
    if (shaperef)
        source = static_cast<NiAVObject*>(shaperef);
    else
        source = nif->GetRootNode();

    int i = idx;
    for (auto& extraData : source->extraDataRefs) {
        BSBehaviorGraphExtraData* bgData = hdr.GetBlock<BSBehaviorGraphExtraData>(extraData);
        if (bgData) {
            if (i == 0) {
                copy_out(name, namelen, bgData->name.get());
                copy_out(buf, buflen, bgData->behaviorGraphFile.get());
                *ctrlBaseSkelP = bgData->controlsBaseSkel;
                return 1;
            }
            else
                i--;
        }
    }
    return 0;
    NIFLY_GUARD_END(0)
};

// Block getter function for NiIntegerExtraData (for getBlock() API)
int getNiIntegerExtraData(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiIntegerExtraData* ied = hdr->GetBlock<NiIntegerExtraData>(blockID);
    NiIntegerExtraDataBuf* buf = static_cast<NiIntegerExtraDataBuf*>(inbuf);

    if (!ied) {
        niflydll::LogWrite("getNiIntegerExtraDataBlock not passed a NiIntegerExtraData node");
        return 1;
    }

    CheckBuf(buf, BUFFER_TYPES::NiIntegerExtraDataBufType, NiIntegerExtraDataBuf);

    buf->nameID = ied->name.GetIndex();
    buf->integerData = ied->integerData;

    return 0;
}

// Convenience setter function (mirrors setStringExtraData pattern)  
void setIntegerExtraData(void* nifref, void* shaperef, char* name, uint32_t value) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiAVObject* target = nullptr;
    if (shaperef)
        target = static_cast<NiAVObject*>(shaperef);
    else
        target = nif->GetRootNode();

    if (target) {
        auto intdata = std::make_unique<NiIntegerExtraData>();
        intdata->name.get() = name;
        intdata->integerData = value;
        nif->AssignExtraData(target, std::move(intdata));
    }
    NIFLY_GUARD_END_VOID
}

// Creator function (for addBlock() API)
int addNiIntegerExtraData(void* nifref, const char* name, void* b, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiIntegerExtraDataBuf* buf = static_cast<NiIntegerExtraDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiIntegerExtraDataBufType, NiIntegerExtraDataBuf);

    auto intData = std::make_unique<NiIntegerExtraData>();
    if (name) intData->name.get() = name;
    intData->integerData = buf->integerData;

    uint32_t newid = NIF_NPOS;
    if (parent != NIF_NPOS) {
        NiAVObject* p = hdr->GetBlock<NiAVObject>(parent);
        if (p) {
            newid = nif->AssignExtraData(p, std::move(intData));
            return newid;
        }
    }

    // No parent supplied (or parent invalid) -> just add the block to header
    newid = hdr->AddBlock(std::move(intData));
    return newid;
}

/* NiIntegersExtraData (PLURAL) -- an array of uint32 rather than the single value
NiIntegerExtraData carries. Starfield stores 'AnimationFlagExtra' this way. The count comes back in
the buffer; the values themselves go through the Len/Data pair below, as the other variable-length
blocks do. */
int getNiIntegersExtraData(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiIntegersExtraData* ied = hdr->GetBlock<NiIntegersExtraData>(blockID);
    NiIntegersExtraDataBuf* buf = static_cast<NiIntegersExtraDataBuf*>(inbuf);

    if (!ied) {
        niflydll::LogWrite("getNiIntegersExtraData not passed a NiIntegersExtraData node");
        return 1;
    }

    CheckBuf(buf, BUFFER_TYPES::NiIntegersExtraDataBufType, NiIntegersExtraDataBuf);

    buf->nameID = ied->name.GetIndex();
    buf->integerCount = uint32_t(ied->integersData.size());

    return 0;
}

/* Fill `values` with up to `count` of the block's integers; returns how many were written. */
int getNiIntegersExtraDataValues(void* nifref, uint32_t blockID, uint32_t* values, int count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiIntegersExtraData* ied = hdr->GetBlock<NiIntegersExtraData>(blockID);
    if (!ied) {
        niflydll::LogWrite("getNiIntegersExtraDataValues not passed a NiIntegersExtraData node");
        return 0;
    }
    int n = std::min(count, int(ied->integersData.size()));
    for (int i = 0; i < n; i++) values[i] = ied->integersData[i];
    return n;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

/* Replace the block's integers with `count` values. */
void setNiIntegersExtraDataValues(void* nifref, uint32_t blockID, uint32_t* values, int count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiIntegersExtraData* ied = hdr->GetBlock<NiIntegersExtraData>(blockID);
    if (!ied) {
        niflydll::LogWrite("setNiIntegersExtraDataValues not passed a NiIntegersExtraData node");
        return;
    }
    ied->integersData.resize(count);
    for (int i = 0; i < count; i++) ied->integersData[i] = values[i];
    NIFLY_GUARD_END_VOID
}

int addNiIntegersExtraData(void* nifref, const char* name, void* b, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiIntegersExtraDataBuf* buf = static_cast<NiIntegersExtraDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiIntegersExtraDataBufType, NiIntegersExtraDataBuf);

    auto intData = std::make_unique<NiIntegersExtraData>();
    if (name) intData->name.get() = name;
    // The values are written afterwards by setNiIntegersExtraDataValues; size the array now so
    // the caller can fill it without a second allocation step.
    intData->integersData.resize(buf->integerCount);

    if (parent != NIF_NPOS) {
        NiAVObject* p = hdr->GetBlock<NiAVObject>(parent);
        if (p) return nif->AssignExtraData(p, std::move(intData));
    }
    return hdr->AddBlock(std::move(intData));
}

/* BoneTranslations (Starfield) -- (bone name, position) pairs. A crowd head's 'BoneTrn' on the
root gives L_Eye and R_Eye relative to C_Head, in metres. The count comes back in the buffer; the
entries travel through the Data pair below. */
int getBoneTranslations(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BoneTranslations* bt = hdr->GetBlock<BoneTranslations>(blockID);
    BoneTranslationsBuf* buf = static_cast<BoneTranslationsBuf*>(inbuf);
    if (!bt) {
        niflydll::LogWrite("getBoneTranslations not passed a BoneTranslations block");
        return 1;
    }
    CheckBuf(buf, BUFFER_TYPES::BoneTranslationsBufType, BoneTranslationsBuf);
    buf->nameID = bt->name.GetIndex();
    buf->translationCount = uint32_t(bt->translations.size());
    return 0;
}

/* Fill `names` with the bone names joined by '\n' (NUL-terminated, cut to `namesLen`) and
`trans` with up to `count` positions. Returns the full length of the joined names, so a caller
can size the buffer with a first call. */
NIFLY_API int getBoneTranslationsData(void* nifref, uint32_t blockID, char* names, int namesLen,
                                      Vector3* trans, int count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    BoneTranslations* bt = nif->GetHeader().GetBlock<BoneTranslations>(blockID);
    if (!bt) {
        niflydll::LogWrite("getBoneTranslationsData not passed a BoneTranslations block");
        return 0;
    }
    std::string joined;
    for (size_t i = 0; i < bt->translations.size(); i++) {
        if (i) joined += '\n';
        joined += bt->translations[i].bone.get();
        if (trans && int(i) < count) trans[i] = bt->translations[i].trans;
    }
    return copy_out(names, namesLen, joined);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

/* Replace the block's entries: `count` bone names joined by '\n', and their positions. */
NIFLY_API void setBoneTranslationsData(void* nifref, uint32_t blockID, const char* names,
                                       Vector3* trans, int count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    BoneTranslations* bt = nif->GetHeader().GetBlock<BoneTranslations>(blockID);
    if (!bt) {
        niflydll::LogWrite("setBoneTranslationsData not passed a BoneTranslations block");
        return;
    }
    std::vector<std::string> bones;
    std::string s(names ? names : "");
    size_t start = 0;
    while (int(bones.size()) < count) {
        size_t nl = s.find('\n', start);
        bones.push_back(s.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    bt->translations.resize(count);
    bt->numTranslations = uint32_t(count);
    for (int i = 0; i < count; i++) {
        bt->translations[i].bone.get() = (i < int(bones.size())) ? bones[i] : std::string();
        bt->translations[i].trans = trans[i];
    }
    NIFLY_GUARD_END_VOID
}

int addBoneTranslations(void* nifref, const char* name, void* b, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BoneTranslationsBuf* buf = static_cast<BoneTranslationsBuf*>(b);
    CheckBuf(buf, BUFFER_TYPES::BoneTranslationsBufType, BoneTranslationsBuf);

    auto bt = std::make_unique<BoneTranslations>();
    if (name) bt->name.get() = name;
    // Entries are written afterwards by setBoneTranslationsData; size the list now.
    bt->numTranslations = buf->translationCount;
    bt->translations.resize(buf->translationCount);

    if (parent != NIF_NPOS) {
        NiAVObject* p = hdr->GetBlock<NiAVObject>(parent);
        if (p) return nif->AssignExtraData(p, std::move(bt));
    }
    return hdr->AddBlock(std::move(bt));
}

int getInvMarker(void* nifref, uint32_t id, void* inbuf)
/* 
* Returns the InvMarker node data, if any. Assumes there is only one.
*   name = receives the name--will be null terminated
*   namelen = length of the name buffer
*   rot = int[3] for X, Y, Z
*   zoom = zoom value
* Return value = true/false whether a BSInvMarker exists
*/
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSInvMarkerBuf* buf = static_cast<BSInvMarkerBuf*>(inbuf);
    BSInvMarker* invm = hdr->GetBlock<BSInvMarker>(id);

    if (!invm) {
        niflydll::LogWrite("getInvMarker not passed an inventory marker node");
        return 1;
    }

    CheckBuf(buf, BUFFER_TYPES::BSInvMarkerBufType, BSInvMarkerBuf);

    std::vector<NiStringRef*> strs;
    invm->GetStringRefs(strs);
    buf->stringRefCount = uint16_t(strs.size());
    buf->nameID = invm->name.GetIndex();
    buf->rot[0] = invm->rotationX;
    buf->rot[1] = invm->rotationY;
    buf->rot[2] = invm->rotationZ;
    buf->zoom = invm->zoom;

    return 0;
};

int getConnectPointParent(void* nifref, int index, ConnectPointBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiAVObject* source = nif->GetRootNode();

    int c = 0;

    for (auto& ed : source->extraDataRefs) {
        BSConnectPointParents* cpl = hdr.GetBlock<BSConnectPointParents>(ed);
        if (cpl) {
            for (auto& cp : cpl->connectPoints) {
                if (c == index) {
                    copy_out(buf->parent, sizeof(buf->parent), cp.root.get());
                    copy_out(buf->name, sizeof(buf->name), cp.variableName.get());
                    assignQ(buf->rotation, cp.rotation);
                    for (int i = 0; i < 3; i++) buf->translation[i] = cp.translation[i];
                    buf->scale = cp.scale;

                    return 1;
                }
                c++;
            };
        };
    };
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int getConnectPointParentCount(void* nifref) {
    NIFLY_GUARD_BEGIN
    /* Return the number of parent connect points on the nif's root node. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiAVObject* source = nif->GetRootNode();

    int c = 0;

    for (auto& ed : source->extraDataRefs) {
        BSConnectPointParents* cpl = hdr.GetBlock<BSConnectPointParents>(ed);
        if (cpl) c += int(cpl->connectPoints.size());
    };
    return c;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int getConnectPointParents(void* nifref, int buflen, ConnectPointBuf* buf) {
    NIFLY_GUARD_BEGIN
    /* Fill buf with up to buflen parent connect points. Returns the number written.
       Call getConnectPointParentCount first to size the buffer. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiAVObject* source = nif->GetRootNode();

    int c = 0;

    for (auto& ed : source->extraDataRefs) {
        BSConnectPointParents* cpl = hdr.GetBlock<BSConnectPointParents>(ed);
        if (cpl) {
            for (auto& cp : cpl->connectPoints) {
                if (c >= buflen) return c;
                copy_out(buf[c].parent, sizeof(buf[c].parent), cp.root.get());
                copy_out(buf[c].name, sizeof(buf[c].name), cp.variableName.get());
                assignQ(buf[c].rotation, cp.rotation);
                for (int i = 0; i < 3; i++) buf[c].translation[i] = cp.translation[i];
                buf[c].scale = cp.scale;
                c++;
            };
        };
    };
    return c;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

void setConnectPointsParent(void* nifref, int buflen, ConnectPointBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);

    auto cplist = std::make_unique<BSConnectPointParents>();
    cplist->name.get() = "CPA";

    for (int i = 0; i < buflen; i++) {
        BSConnectPoint cp;
        cp.root = NiString(buf[i].parent);
        cp.variableName = NiString(buf[i].name);
        cp.rotation.w = buf[i].rotation[0];
        cp.rotation.x = buf[i].rotation[1];
        cp.rotation.y = buf[i].rotation[2];
        cp.rotation.z = buf[i].rotation[3];
        for (int j = 0; j < 3; j++) cp.translation[j] = buf[i].translation[j];
        cp.scale = buf[i].scale;
        cplist->connectPoints.push_back(cp);
    }
    nif->AssignExtraData(nif->GetRootNode(), std::move(cplist));
    NIFLY_GUARD_END_VOID
}

int getConnectPointChild(void* nifref, int index, char* buf) {
    NIFLY_GUARD_BEGIN
    /* Return child connect point information 
    *   index: connect point to return
    *   buf: associated name, must accept 256 characters
        returns 0: no child at index; -1: not skinned; 1: skinned */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiAVObject* source = nif->GetRootNode();

    int c = 0;

    for (auto& ed : source->extraDataRefs) {
        BSConnectPointChildren* cpl = hdr.GetBlock<BSConnectPointChildren>(ed);
        if (cpl) {
            for (auto& cp : cpl->targets) {
                if (c == index) {
                    copy_out(buf, 256, cp.get());
                    return cpl->skinned? 1: -1;
                }
                c++;
            };
        };
    };
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int getConnectPointChildLen(void* nifref) {
    NIFLY_GUARD_BEGIN
    /* Return the number of bytes needed to hold all child connect point names as a
       null-separated list (each name including its terminator). */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiAVObject* source = nif->GetRootNode();

    int len = 0;

    for (auto& ed : source->extraDataRefs) {
        BSConnectPointChildren* cpl = hdr.GetBlock<BSConnectPointChildren>(ed);
        if (cpl) {
            for (auto& cp : cpl->targets) len += int(cp.length()) + 1;
        };
    };
    return len;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int getConnectPointChildren(void* nifref, int buflen, char* buf) {
    NIFLY_GUARD_BEGIN
    /* Fill buf with the child connect point names, null-separated. Names that do not
       fit in buflen are omitted.
       returns 0: no children; -1: not skinned; 1: skinned */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiAVObject* source = nif->GetRootNode();

    int i = 0;
    int found = 0;

    for (auto& ed : source->extraDataRefs) {
        BSConnectPointChildren* cpl = hdr.GetBlock<BSConnectPointChildren>(ed);
        if (cpl) {
            found = cpl->skinned ? 1 : -1;
            for (auto& cp : cpl->targets) {
                int n = int(cp.length()) + 1;
                if (i + n > buflen) return found;
                copy_out(&buf[i], buflen - i, cp.get());
                i += n;
            };
        };
    };
    return found;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

void setConnectPointsChild(void* nifref, int isSkinned, int buflen, const char* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);

    auto cplist = std::make_unique<BSConnectPointChildren>();
    cplist->name.get() = "CPT";
    cplist->skinned = isSkinned;

    for (size_t i = 0; i < buflen; ) {
        NiString s = NiString(&buf[i]);
        cplist->targets.push_back(s);
        i += s.length() + 1;
    }
    nif->AssignExtraData(nif->GetRootNode(), std::move(cplist));
    NIFLY_GUARD_END_VOID
}

int getBSFurnitureMarkerNode(void* nifref, uint32_t id, void* inbuf)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSFurnitureMarkerNode* fm = hdr->GetBlock<BSFurnitureMarkerNode>(id);
    BSFurnitureMarkerNodeBuf* buf = static_cast<BSFurnitureMarkerNodeBuf*>(inbuf);

    if (!fm) {
        niflydll::LogWrite("getBSFurnitureMarkerNode not passed a BSFurnitureMarkerNode node");
        return 1;
    }
    CheckBuf(buf, BUFFER_TYPES::BSFurnitureMarkerNodeBufType, BSFurnitureMarkerNodeBuf);

    buf->nameID = fm->name.GetIndex();
    buf->position_count = fm->positions.size();

    return 0;
}

int addBSFurnitureMarkerNode(void* nifref, const char* name, void* properties, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSFurnitureMarkerNodeBuf* buf = static_cast<BSFurnitureMarkerNodeBuf*>(properties);
    NiAVObject* parentObj = hdr->GetBlock<NiAVObject>(parent);

    CheckBuf(buf, BUFFER_TYPES::BSFurnitureMarkerNodeBufType, BSFurnitureMarkerNodeBuf);

    auto fm = std::make_unique<BSFurnitureMarkerNode>();
    fm->name.get() = name ? name : "";

    int newid = nif->AssignExtraData(parentObj, std::move(fm));
    return newid;
}

NIFLY_API int getFurnitureMarkerPosition(void* nifref, int id, int index, FurnitureMarkerDataBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSFurnitureMarkerNode* fm = hdr->GetBlock<BSFurnitureMarkerNode>(id);

    if (!fm || index < 0 || index >= int(fm->positions.size())) {
        niflydll::LogWrite("getFurnitureMarkerPosition: Invalid node or index");
        return 1;
    }

    auto& pos = fm->positions[index];
    for (int i = 0; i < 3; i++) buf->offset[i] = pos.offset[i];
    buf->heading = pos.heading;
    buf->animationType = pos.animationType;
    buf->entryPoints = pos.entryPoints;

    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int addFurnitureMarkerPosition(void* nifref, int id, FurnitureMarkerDataBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSFurnitureMarkerNode* fm = hdr->GetBlock<BSFurnitureMarkerNode>(id);

    if (!fm) {
        niflydll::LogWrite("addFurnitureMarkerPosition: Invalid node");
        return 1;
    }

    FurniturePosition pos;
    for (int i = 0; i < 3; i++) pos.offset[i] = buf->offset[i];
    pos.heading = buf->heading;
    pos.animationType = buf->animationType;
    pos.entryPoints = buf->entryPoints;

    fm->positions.push_back(pos);
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// =================== BSDecalPlacementVectorExtraData ===================

int getBSDecalPlacementVectorExtraData(void* nifref, uint32_t blockID, void* inbuf)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSDecalPlacementVectorExtraData* dp = hdr->GetBlock<BSDecalPlacementVectorExtraData>(blockID);
    BSDecalPlacementVectorExtraDataBuf* buf = static_cast<BSDecalPlacementVectorExtraDataBuf*>(inbuf);

    if (!dp) {
        niflydll::LogWrite("getBSDecalPlacementVectorExtraData: Invalid block");
        return 1;
    }
    CheckBuf(buf, BUFFER_TYPES::BSDecalPlacementVectorExtraDataBufType, BSDecalPlacementVectorExtraDataBuf);

    buf->nameID = dp->name.GetIndex();
    buf->numVectorBlocks = static_cast<uint16_t>(dp->decalVectorBlocks.size());

    return 0;
}

int addBSDecalPlacementVectorExtraData(void* nifref, const char* name, void* properties, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSDecalPlacementVectorExtraDataBuf* buf = static_cast<BSDecalPlacementVectorExtraDataBuf*>(properties);
    NiAVObject* parentObj = hdr->GetBlock<NiAVObject>(parent);

    CheckBuf(buf, BUFFER_TYPES::BSDecalPlacementVectorExtraDataBufType, BSDecalPlacementVectorExtraDataBuf);

    auto dp = std::make_unique<BSDecalPlacementVectorExtraData>();
    dp->name.get() = name ? name : "";

    int newid = nif->AssignExtraData(parentObj, std::move(dp));
    return newid;
}

NIFLY_API int getDecalVectorBlockCount(void* nifref, int id, int blockIndex, uint16_t* count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSDecalPlacementVectorExtraData* dp = hdr->GetBlock<BSDecalPlacementVectorExtraData>(id);

    if (!dp || blockIndex < 0 || blockIndex >= int(dp->decalVectorBlocks.size())) {
        niflydll::LogWrite("getDecalVectorBlockCount: Invalid block or index");
        return 1;
    }

    *count = static_cast<uint16_t>(dp->decalVectorBlocks[blockIndex].points.size());
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getDecalVector(void* nifref, int id, int blockIndex, int vectorIndex, DecalVectorBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSDecalPlacementVectorExtraData* dp = hdr->GetBlock<BSDecalPlacementVectorExtraData>(id);

    if (!dp || blockIndex < 0 || blockIndex >= int(dp->decalVectorBlocks.size())) {
        niflydll::LogWrite("getDecalVector: Invalid block or block index");
        return 1;
    }

    auto& block = dp->decalVectorBlocks[blockIndex];
    if (vectorIndex < 0 || vectorIndex >= int(block.points.size())) {
        niflydll::LogWrite("getDecalVector: Invalid vector index");
        return 1;
    }

    auto& pt = block.points[vectorIndex];
    auto& nm = block.normals[vectorIndex];
    buf->point[0] = pt.x; buf->point[1] = pt.y; buf->point[2] = pt.z;
    buf->normal[0] = nm.x; buf->normal[1] = nm.y; buf->normal[2] = nm.z;

    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int addDecalVectorBlock(void* nifref, int id) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSDecalPlacementVectorExtraData* dp = hdr->GetBlock<BSDecalPlacementVectorExtraData>(id);

    if (!dp) {
        niflydll::LogWrite("addDecalVectorBlock: Invalid block");
        return 1;
    }

    DecalVectorBlock newBlock;
    dp->decalVectorBlocks.push_back(newBlock);
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int addDecalVector(void* nifref, int id, int blockIndex, DecalVectorBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSDecalPlacementVectorExtraData* dp = hdr->GetBlock<BSDecalPlacementVectorExtraData>(id);

    if (!dp || blockIndex < 0 || blockIndex >= int(dp->decalVectorBlocks.size())) {
        niflydll::LogWrite("addDecalVector: Invalid block or block index");
        return 1;
    }

    auto& block = dp->decalVectorBlocks[blockIndex];
    Vector3 pt, nm;
    pt.x = buf->point[0]; pt.y = buf->point[1]; pt.z = buf->point[2];
    nm.x = buf->normal[0]; nm.y = buf->normal[1]; nm.z = buf->normal[2];
    block.points.push_back(pt);
    block.normals.push_back(nm);

    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int setInvMarker(void* nifref, const char* name, void* buffer, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSInvMarkerBuf* buf = static_cast<BSInvMarkerBuf*>(buffer);

    auto inv = std::make_unique<BSInvMarker>();
    // No name given: vanilla's. (A std::string made from a null pointer is an access violation.)
    inv->name.get() = (name && *name) ? name : "INV";
    inv->rotationX = buf->rot[0];
    inv->rotationY = buf->rot[1];
    inv->rotationZ = buf->rot[2];
    inv->zoom = buf->zoom;
    
    NiAVObject* p = hdr->GetBlock<NiAVObject>(parent);
   return nif->AssignExtraData(p, std::move(inv));
}

int getBSXFlags(void* nifref, uint32_t id, void* inbuf)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSXFlags* f = hdr->GetBlock<BSXFlags>(id);
    BSXFlagsBuf* buf = static_cast<BSXFlagsBuf*>(inbuf);

    if (!f) {
        niflydll::LogWrite("getBSXFlags not passed an BSX Flags node");
        return 1;
    }

    CheckBuf(buf, BUFFER_TYPES::BSXFlagsBufType, BSXFlagsBuf);

	buf->nameID = f->name.GetIndex();
    buf->integerData = f->integerData;
    return 0;
}

int setBSXFlags(void* nifref, const char* name, void* buffer, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSXFlagsBuf* buf = static_cast<BSXFlagsBuf*>(buffer);

    CheckBuf(buf, BUFFER_TYPES::BSXFlagsBufType, BSXFlagsBuf);

    auto bsx = std::make_unique<BSXFlags>();
    bsx->name.get() = name;
    bsx->integerData = buf->integerData;
    return nif->AssignExtraData(hdr->GetBlock<NiNode>(parent), std::move(bsx));
}

void setBGExtraData(void* nifref, void* shaperef, char* name, char* buf, int controlsBaseSkel) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiAVObject* target = nullptr;
    if (shaperef)
        target = static_cast<NiAVObject*>(shaperef);
    else
        target = nif->GetRootNode();

    if (target) {
        auto strdata = std::make_unique<BSBehaviorGraphExtraData>();
        strdata->name.get() = name;
        strdata->behaviorGraphFile.get() = buf;
        strdata->controlsBaseSkel = controlsBaseSkel;
        nif->AssignExtraData(target, std::move(strdata));
    }
    NIFLY_GUARD_END_VOID
};

int getBSBound(void* nifref, uint32_t id, void* inbuf)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSBound* b = hdr->GetBlock<BSBound>(id);
    BSBoundBuf* buf = static_cast<BSBoundBuf*>(inbuf);

    if (!b) {
        niflydll::LogWrite("getBSBound not passed a BSBound node");
        return 1;
    }
    CheckBuf(buf, BUFFER_TYPES::BSBoundBufType, BSBoundBuf);
	buf->id = id;
	buf->nameID = b->name.GetIndex();
    buf->center[0] = b->center[0];
    buf->center[1] = b->center[1];
    buf->center[2] = b->center[2];
    buf->halfExtents[0] = b->halfExtents[0];
    buf->halfExtents[1] = b->halfExtents[1];
    buf->halfExtents[2] = b->halfExtents[2];

    return 0;
}

int addBSBound(void* nifref, const char* name, void* properties, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSBoundBuf* buf = static_cast<BSBoundBuf*>(properties);
	NiAVObject* parentObj = hdr->GetBlock<NiAVObject>(parent);

    CheckBuf(buf, BUFFER_TYPES::BSBoundBufType, BSBoundBuf);
    auto bsbound = std::make_unique<BSBound>();
    bsbound->name.get() = name; 
    bsbound->center[0] = buf->center[0];
    bsbound->center[1] = buf->center[1];
    bsbound->center[2] = buf->center[2];
    bsbound->halfExtents[0] = buf->halfExtents[0];
    bsbound->halfExtents[1] = buf->halfExtents[1];
    bsbound->halfExtents[2] = buf->halfExtents[2];

    return nif->AssignExtraData(parentObj, std::move(bsbound));
}

int getBSBoneLODExtraData(void* nifref, uint32_t id, void* inbuf)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSBoneLODExtraData* b = hdr->GetBlock<BSBoneLODExtraData>(id);
    BSBoneLODExtraDataBuf* buf = static_cast<BSBoneLODExtraDataBuf*>(inbuf);

    if (!b) {
        niflydll::LogWrite("getBSBoneLODExtraData not passed a BSBoneLODExtraData node");
        return 1;
    }
    CheckBuf(buf, BUFFER_TYPES::BSBoneLODExtraDataBufType, BSBoneLODExtraDataBuf);
	buf->id = id;
	buf->nameID = b->name.GetIndex();
    buf->lodCount = b->boneLODs.size();

    return 0;
}

int getBoneLODInfo(void* nifref, uint32_t id, void* lodbuf, int bufLen)
/* Read BSBoneLOD infos. Return the number of infos that actually exist. */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSBoneLODExtraData* b = hdr->GetBlock<BSBoneLODExtraData>(id);
    BSBoneLODInfoBuf* buf = static_cast<BSBoneLODInfoBuf*>(lodbuf);
    if (!b) {
        niflydll::LogWrite("getBoneLODInfo not passed a BSBoneLODExtraData node");
        return 1;
    }
    for (int i=0; i < bufLen && i < int(b->boneLODs.size()); i++) {
        buf[i].distance = b->boneLODs[i].distance;
        buf[i].nameID = b->boneLODs[i].boneName.GetIndex();
	}
    return b->boneLODs.size();
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int addBSBoneLODExtraData(void* nifref, const char* name, void* properties, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSBoneLODExtraDataBuf* buf = static_cast<BSBoneLODExtraDataBuf*>(properties);
	NiAVObject* parentObj = hdr->GetBlock<NiAVObject>(parent);

    CheckBuf(buf, BUFFER_TYPES::BSBoneLODExtraDataBufType, BSBoneLODExtraDataBuf);
    auto b = std::make_unique<BSBoneLODExtraData>();
    b->name.get() = name; 

    return nif->AssignExtraData(parentObj, std::move(b));
}

int setBoneLOD(void* nifref, int id, int buflen, BSBoneLODInfoBuf* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
	NiHeader* hdr = &nif->GetHeader();
	BSBoneLODExtraData* b = hdr->GetBlock<BSBoneLODExtraData>(id);

    if (!b) {
        niflydll::LogWrite("setBoneLOD not passed a BSBoneLODExtraData node");
        return 1;
	}

    //auto lods = std::make_unique<NiSyncVector<BoneLOD>>();
    for (int i = 0; i < buflen; i++) {
		auto thisLOD = std::make_unique<BoneLOD>();
		thisLOD->distance = buf[i].distance;
		thisLOD->boneName = hdr->GetStringById(buf[i].nameID);
		b->boneLODs.push_back(*thisLOD);
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

/* ********************* ERROR REPORTING ********************* */

void clearMessageLog() {
    NIFLY_GUARD_BEGIN
    niflydll::LogInit();
    NIFLY_GUARD_END_VOID
};

int getMessageLog(char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    if (buf)
        return niflydll::LogGet(buf, buflen);
    else
        return niflydll::LogGetLen();
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


/* ***************************** COLLISION OBJECTS ***************************** */


int getCollisionObject(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiCollisionObjectBuf* coBuf = static_cast<NiCollisionObjectBuf*>(inbuf);
    NiCollisionObject* node = hdr->GetBlock<NiCollisionObject>(blockID);

    CheckID(node);

    if (coBuf->bufSize < sizeof(NiCollisionObjectBuf)) {
        niflydll::LogWrite("ERROR: NiCollisionObjectBuf buffer wrong size.");
        return 2;
    }

    coBuf->targetID = node->targetRef.index;

    if (coBuf->bufType == BUFFER_TYPES::bhkNiCollisionObjectBufType ||
        coBuf->bufType == BUFFER_TYPES::bhkCollisionObjectBufType ||
        coBuf->bufType == BUFFER_TYPES::bhkPCollisionObjectBufType ||
        coBuf->bufType == BUFFER_TYPES::bhkSPCollisionObjectBufType) {
        bhkCollisionObjectBuf* collbuf = static_cast<bhkCollisionObjectBuf*>(inbuf);
        bhkNiCollisionObject* collNode = hdr->GetBlock<bhkNiCollisionObject>(blockID);
        std::vector<uint32_t> ch;
        node->GetChildIndices(ch);
        collbuf->bodyID = collNode->bodyRef.index;
        collbuf->flags = collNode->flags;
        collbuf->childCount = uint16_t(ch.size());
    }
    return 0;
};

int getBlendCollisionObject(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkBlendCollisionObjectBuf* coBuf = static_cast<bhkBlendCollisionObjectBuf*>(inbuf);
    bhkBlendCollisionObject* node = hdr->GetBlock<bhkBlendCollisionObject>(blockID);

    CheckID(node);

    if (coBuf->bufSize < sizeof(bhkBlendCollisionObjectBuf)) {
        niflydll::LogWrite("ERROR: getBlendCollisionObject buffer wrong size.");
        return 2;
    }

    coBuf->targetID = node->targetRef.index;

    std::vector<uint32_t> ch;
    node->GetChildIndices(ch);
    coBuf->bodyID = node->bodyRef.index;
    coBuf->flags = node->flags;
    coBuf->childCount = uint16_t(ch.size());
    coBuf->heirGain = node->heirGain;
    coBuf->velGain = node->velGain;

    return 0;
};

void* getCollision(void* nifref, void* noderef) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiNode* node = static_cast<nifly::NiNode*>(noderef);

    return hdr.GetBlock(node->collisionRef);
};

int setCollision(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiCollisionObjectBuf* coBuf = static_cast<NiCollisionObjectBuf*>(inbuf);
    NiNode* theTarget = nullptr;
    uint32_t targetIndex = NIF_NPOS;
    uint32_t newid = NIF_NPOS;
    NiCollisionObject* co = hdr->GetBlock<NiCollisionObject>(id);

    CheckID(co);

    if (coBuf->targetID != NIF_NPOS) {
        NiAVObject* theTarget = hdr->GetBlock<NiAVObject>(coBuf->targetID);
        theTarget->collisionRef.index = newid;
    }

    if (coBuf->bufType == BUFFER_TYPES::bhkCollisionObjectBufType) {
        bhkCollisionObjectBuf* collBuf = static_cast<bhkCollisionObjectBuf*>(inbuf);
        bhkCollisionObject* c = static_cast<bhkCollisionObject*>(co);
        if (!c) {
            niflydll::LogWrite("ERROR: Node is not a bhkCollisionObject.");
            return 1;
        }
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkNiCollisionObjectBufType) {
        bhkNiCollisionObjectBuf* collBuf = static_cast<bhkNiCollisionObjectBuf*>(inbuf);
        bhkNiCollisionObject* c = static_cast<bhkNiCollisionObject*>(co);
        if (!c) {
            niflydll::LogWrite("ERROR: Node is not a bhkNiCollisionObject.");
            return 1;
        }
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkCollisionObjectBufType) {
        bhkCollisionObjectBuf* collBuf = static_cast<bhkCollisionObjectBuf*>(inbuf);
        bhkCollisionObject* c = static_cast<bhkCollisionObject*>(co);
        if (!c) {
            niflydll::LogWrite("ERROR: Node is not a bhkCollisionObject.");
            return 1;
        }
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkPCollisionObjectBufType) {
        bhkPCollisionObjectBuf* collBuf = static_cast<bhkPCollisionObjectBuf*>(inbuf);
        bhkPCollisionObject* c = static_cast<bhkPCollisionObject*>(co);
        if (!c) {
            niflydll::LogWrite("ERROR: Node is not a bhkPCollisionObject.");
            return 1;
        }
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkSPCollisionObjectBufType) {
        bhkSPCollisionObjectBuf* collBuf = static_cast<bhkSPCollisionObjectBuf*>(inbuf);
        bhkSPCollisionObject* c = static_cast<bhkSPCollisionObject*>(co);
        if (!c) {
            niflydll::LogWrite("ERROR: Node is not a bhkSPCollisionObject.");
            return 1;
        }
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
    }

    return 0;

};

int addCollision(void* nifref, const char* name, void* buf, uint32_t parent) 
/* 
*  name - ignored
*  buf - properties
*  parent - target object; if NIF_NPOS then get target from buf
*/
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiCollisionObjectBuf* coBuf = static_cast<NiCollisionObjectBuf*>(buf);
    NiNode* theTarget = nullptr;
    uint32_t targetIndex = NIF_NPOS;
    uint32_t newid = NIF_NPOS;

    if (parent != NIF_NPOS) {
        targetIndex = parent;
        theTarget = hdr->GetBlock<NiNode>(parent);
    }
    else if (coBuf->targetID != NIF_NPOS) {
        targetIndex = coBuf->targetID;
        theTarget = hdr->GetBlock<NiNode>(coBuf->targetID);
    }
    else {
        targetIndex = 0;
        theTarget = nif->GetRootNode();
    }

    if (coBuf->bufType == BUFFER_TYPES::bhkCollisionObjectBufType) {
        bhkCollisionObjectBuf* collBuf = static_cast<bhkCollisionObjectBuf*>(buf);
        auto c = std::make_unique<bhkCollisionObject>();
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
        newid = nif->GetHeader().AddBlock(std::move(c));
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkNiCollisionObjectBufType) {
        bhkNiCollisionObjectBuf* collBuf = static_cast<bhkNiCollisionObjectBuf*>(buf);
        auto c = std::make_unique<bhkNiCollisionObject>();
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
        newid = nif->GetHeader().AddBlock(std::move(c));
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkCollisionObjectBufType) {
        bhkCollisionObjectBuf* collBuf = static_cast<bhkCollisionObjectBuf*>(buf);
        auto c = std::make_unique<bhkCollisionObject>();
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
        newid = nif->GetHeader().AddBlock(std::move(c));
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkPCollisionObjectBufType) {
        bhkPCollisionObjectBuf* collBuf = static_cast<bhkPCollisionObjectBuf*>(buf);
        auto c = std::make_unique<bhkPCollisionObject>();
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
        newid = nif->GetHeader().AddBlock(std::move(c));
    }
    else if (coBuf->bufType == BUFFER_TYPES::bhkSPCollisionObjectBufType) {
        bhkSPCollisionObjectBuf* collBuf = static_cast<bhkSPCollisionObjectBuf*>(buf);
        auto c = std::make_unique<bhkSPCollisionObject>();
        c->bodyRef.index = collBuf->bodyID;
        c->targetRef.index = targetIndex;
        c->flags = collBuf->flags;
        newid = nif->GetHeader().AddBlock(std::move(c));
    }

    if (theTarget) theTarget->collisionRef.index = newid;
    
    return newid;
};

int setRigidBody(void* nifref, uint32_t blockID, void* buffer) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkRigidBodyBuf* buf = static_cast<bhkRigidBodyBuf*>(buffer);
    bhkRigidBody* theBody = hdr->GetBlock<bhkRigidBody>(blockID);

    CheckID(theBody);

    if ((buf->bufType != BUFFER_TYPES::bhkRigidBodyBufType && buf->bufType != BUFFER_TYPES::bhkRigidBodyTBufType)
        || buf->bufSize != sizeof(bhkRigidBodyBuf)) {
        niflydll::LogWriteEf("%s called with bad buffer: type=%d, size=%d.", __FUNCTION__, buf->bufType, buf->bufSize); \
            return 2;
    }

    theBody->collisionFilter.layer = buf->collisionFilter_layer;
    theBody->collisionFilter.flagsAndParts = buf->collisionFilter_flags;
    theBody->collisionFilter.group = buf->collisionFilter_group;
    theBody->broadPhaseType = buf->broadPhaseType;
    theBody->prop.data = buf->prop_data;
    theBody->prop.size = buf->prop_size;
    theBody->prop.capacityAndFlags = buf->prop_flags;
    theBody->collisionResponse = static_cast<hkResponseType>(buf->collisionResponse);
    theBody->processContactCallbackDelay = buf->processContactCallbackDelay;
    theBody->unkInt1 = buf->unknownInt1;
    theBody->collisionFilterCopy.layer = buf->collisionFilterCopy_layer;
    theBody->collisionFilterCopy.flagsAndParts = buf->collisionFilterCopy_flags;
    theBody->collisionFilterCopy.group = buf->collisionFilterCopy_group;
    theBody->unkShorts2[0] = (buf->unused2_1 & 0xFF) | (buf->unused2_2 << 8);
    theBody->unkShorts2[1] = (buf->unused2_3 & 0xFF) | (buf->unused2_4 << 8);
    theBody->unkShorts2[2] = buf->unknownInt2 & 0xFFFF;
    theBody->unkShorts2[3] = (buf->unknownInt2 >> 8) & 0xFFFF;
    theBody->unkShorts2[4] = (buf->collisionResponse2 & 0xFF) | (buf->unused2_1 << 8);
    theBody->unkShorts2[5] = buf->processContactCallbackDelay2;
    theBody->translation.x = buf->translation_x;
    theBody->translation.y = buf->translation_y;
    theBody->translation.z = buf->translation_z;
    theBody->translation.w = buf->translation_w;
    theBody->rotation.x = buf->rotation_x;
    theBody->rotation.y = buf->rotation_y;
    theBody->rotation.z = buf->rotation_z;
    theBody->rotation.w = buf->rotation_w;
    theBody->linearVelocity.x = buf->linearVelocity_x;
    theBody->linearVelocity.y = buf->linearVelocity_y;
    theBody->linearVelocity.z = buf->linearVelocity_z;
    theBody->linearVelocity.w = buf->linearVelocity_w;
    theBody->angularVelocity.x = buf->angularVelocity_x;
    theBody->angularVelocity.y = buf->angularVelocity_y;
    theBody->angularVelocity.z = buf->angularVelocity_z;
    theBody->angularVelocity.w = buf->angularVelocity_w;
    for (int i = 0; i < 12; i++) theBody->inertiaMatrix[i] = buf->inertiaMatrix[i];
    theBody->center.x = buf->center_x;
    theBody->center.y = buf->center_y;
    theBody->center.z = buf->center_z;
    theBody->center.w = buf->center_w;
    theBody->mass = buf->mass;
    theBody->linearDamping = buf->linearDamping;
    theBody->angularDamping = buf->angularDamping;
    theBody->timeFactor = buf->timeFactor;
    theBody->gravityFactor = buf->gravityFactor;
    theBody->friction = buf->friction;
    theBody->rollingFrictionMult = buf->rollingFrictionMult;
    theBody->restitution = buf->restitution;
    theBody->maxLinearVelocity = buf->maxLinearVelocity;
    theBody->maxAngularVelocity = buf->maxAngularVelocity;
    theBody->penetrationDepth = buf->penetrationDepth;
    theBody->motionSystem = buf->motionSystem;
    theBody->deactivatorType = buf->deactivatorType;
    theBody->solverDeactivation = buf->solverDeactivation;
    theBody->qualityType = buf->qualityType;
    theBody->autoRemoveLevel = buf->autoRemoveLevel;
    theBody->responseModifierFlag = buf->responseModifierFlag;
    theBody->numShapeKeysInContactPointProps = buf->numShapeKeysInContactPointProps;
    theBody->forceCollideOntoPpu = buf->forceCollideOntoPpu;
    theBody->bodyFlagsInt = buf->bodyFlagsInt;
    theBody->bodyFlags = buf->bodyFlags;
    theBody->shapeRef.index = buf->shapeID;

    return 0;
};

int addRigidBody(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkRigidBodyBuf* buf = static_cast<bhkRigidBodyBuf*>(buffer);

    std::unique_ptr<bhkRigidBody> theBody;
    if (buf->bufType == bhkRigidBodyTBufType)
        theBody = std::make_unique<bhkRigidBodyT>();
    else
        theBody = std::make_unique<bhkRigidBody>();

    int newid = nif->GetHeader().AddBlock(std::move(theBody));

    if (setRigidBody(nifref, newid, buffer) == 0)
        if (parent != NIF_NPOS) {
            bhkNiCollisionObject* coll = hdr->GetBlock<bhkNiCollisionObject>(parent);
            if (coll) coll->bodyRef.index = newid;
        }

    return newid;
};

NIFLY_API void* getCollTarget(void* nifref, void* node) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::bhkCollisionObject* theNode = static_cast<nifly::bhkCollisionObject*>(node);
    if (theNode)
        return hdr.GetBlock(theNode->targetRef);
    else
        return nullptr;
    NIFLY_GUARD_END(nullptr)
}

NIFLY_API int getCollFlags(void* node) {
    NIFLY_GUARD_BEGIN
    nifly::bhkCollisionObject* theNode = static_cast<nifly::bhkCollisionObject*>(node);
    if (theNode) {
        return theNode->flags;
    }
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getCollBodyBlockname(void* nifref, int nodeIndex, char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::bhkRigidBody* theBody = hdr.GetBlock<bhkRigidBody>(nodeIndex);

    if (theBody) {
        std::string name = theBody->GetBlockName();
        copy_out(buf, buflen, name);
        return int(name.length());
    }
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int getRigidBodyProps(void* nifref, uint32_t nodeIndex, void* inbuf)
/*
    Return the rigid body details. Return value = 1 if the node is a rigid body, 0 if not 
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::bhkWorldObject* theWO = hdr->GetBlock<bhkWorldObject>(nodeIndex);
    nifly::bhkRigidBody* theBody = hdr->GetBlock<bhkRigidBody>(nodeIndex);
    nifly::bhkRigidBody* theBodyT = hdr->GetBlock<bhkRigidBodyT>(nodeIndex);
    bhkRigidBodyBuf* buf = static_cast<bhkRigidBodyBuf*>(inbuf);

    if (!theWO and !theBody) {
        niflydll::LogWrite("ERROR: Node is not a bhkRigidBody.");
        return 1;
    }
    if (buf->bufSize != sizeof(bhkRigidBodyBuf)) {
        niflydll::LogWrite("getRigidBodyProps given wrong size buffer");
        return 2;
    }

    if (theBodyT) buf->bufType = BUFFER_TYPES::bhkRigidBodyTBufType;
    else buf->bufType = BUFFER_TYPES::bhkRigidBodyBufType;

    if (theWO) {
        std::vector<uint32_t> ch;
        theWO->GetChildIndices(ch);
        buf->childCount = uint16_t(ch.size());
        buf->shapeID = theWO->shapeRef.index;
        buf->collisionFilter_layer = theWO->collisionFilter.layer;
        buf->collisionFilter_flags = theWO->collisionFilter.flagsAndParts;
        buf->collisionFilter_group = theWO->collisionFilter.group;
        buf->broadPhaseType = theWO->broadPhaseType;
        buf->prop_data = theWO->prop.data;
        buf->prop_size = theWO->prop.size;
        buf->prop_flags = theWO->prop.capacityAndFlags;
    }
    if (theBody) {
        buf->collisionResponse = theBody->collisionResponse;
        buf->processContactCallbackDelay = theBody->processContactCallbackDelay;
        buf->unknownInt1 = theBody->unkInt1;
        buf->collisionFilterCopy_layer = theBody->collisionFilterCopy.layer;
        buf->collisionFilterCopy_flags = theBody->collisionFilterCopy.flagsAndParts;
        buf->collisionFilterCopy_group = theBody->collisionFilterCopy.group;
        buf->unused2_1 = theBody->unkShorts2[0] & 0xFF;
        buf->unused2_2 = (theBody->unkShorts2[0] >> 8) & 0xFF;
        buf->unused2_3 = theBody->unkShorts2[1] & 0xFF;
        buf->unused2_4 = (theBody->unkShorts2[1] >> 8) & 0xFF;
        buf->unknownInt2 = theBody->unkShorts2[2] & (theBody->unkShorts2[3] << 16);
        buf->collisionResponse2 = theBody->unkShorts2[4] & 0xFF;
        buf->unused3 = (theBody->unkShorts2[4] >> 8) & 0xFF;
        buf->processContactCallbackDelay2 = theBody->unkShorts2[5];
        buf->translation_x = theBody->translation.x;
        buf->translation_y = theBody->translation.y;
        buf->translation_z = theBody->translation.z;
        buf->translation_w = theBody->translation.w;
        buf->rotation_x = theBody->rotation.x;
        buf->rotation_y = theBody->rotation.y;
        buf->rotation_z = theBody->rotation.z;
        buf->rotation_w = theBody->rotation.w;
        buf->linearVelocity_x = theBody->linearVelocity.x;
        buf->linearVelocity_y = theBody->linearVelocity.y;
        buf->linearVelocity_z = theBody->linearVelocity.z;
        buf->linearVelocity_w = theBody->linearVelocity.w;
        buf->angularVelocity_x = theBody->angularVelocity.x;
        buf->angularVelocity_y = theBody->angularVelocity.y;
        buf->angularVelocity_z = theBody->angularVelocity.z;
        buf->angularVelocity_w = theBody->angularVelocity.w;
        for (int i=0; i < 12; i++) buf->inertiaMatrix[i] = theBody->inertiaMatrix[i];
        buf->center_x = theBody->center.x;
        buf->center_y = theBody->center.y;
        buf->center_z = theBody->center.z;
        buf->center_w = theBody->center.w;
        buf->mass = theBody->mass;
        buf->linearDamping = theBody->linearDamping;
        buf->angularDamping = theBody->angularDamping;
        buf->timeFactor = theBody->timeFactor;
        buf->gravityFactor = theBody->gravityFactor;
        buf->friction = theBody->friction;
        buf->rollingFrictionMult = theBody->rollingFrictionMult;
        buf->restitution = theBody->restitution;
        buf->maxLinearVelocity = theBody->maxLinearVelocity;
        buf->maxAngularVelocity = theBody->maxAngularVelocity;
        buf->penetrationDepth = theBody->penetrationDepth;
        buf->motionSystem = theBody->motionSystem;
        buf->deactivatorType = theBody->deactivatorType;
        buf->solverDeactivation = theBody->solverDeactivation;
        buf->qualityType = theBody->qualityType;
        buf->autoRemoveLevel = theBody->autoRemoveLevel;
        buf->responseModifierFlag = theBody->responseModifierFlag;
        buf->numShapeKeysInContactPointProps = theBody->numShapeKeysInContactPointProps;
        buf->forceCollideOntoPpu = theBody->forceCollideOntoPpu;
        buf->constraintCount = theBody->constraintRefs.GetSize();
        buf->bodyFlagsInt = theBody->bodyFlagsInt;
        buf->bodyFlags = theBody->bodyFlags;
    }
    return 0;
}

int getbhkNPCollisionObject(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkNPCollisionObjectBuf* coBuf = static_cast<bhkNPCollisionObjectBuf*>(inbuf);
    bhkNPCollisionObject* node = hdr->GetBlock<bhkNPCollisionObject>(blockID);

    CheckID(node);

    if (coBuf->bufSize < sizeof(bhkNPCollisionObjectBuf)) {
        niflydll::LogWrite("ERROR: bhkNPCollisionObjectBuf buffer wrong size.");
        return 2;
    }

    coBuf->targetID = node->targetRef.index;
    coBuf->flags = node->flags;
    coBuf->dataID = node->bodyRef.index;  // In bhkNPCollisionObject, bodyRef actually points to bhkPhysicsSystem data
    coBuf->bodyID = node->bodyID;

    return 0;
}

int getSimpleShapePhantom(void* nifref, uint32_t nodeIndex, void* inbuf)
/*
    Return the rigid body details. Return value = 1 if the node is a rigid body, 0 if not
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::bhkSimpleShapePhantom* theBody = hdr->GetBlock<bhkSimpleShapePhantom>(nodeIndex);
    bhkSimpleShapePhantomBuf* buf = static_cast<bhkSimpleShapePhantomBuf*>(inbuf);

    CheckID(theBody);
    CheckBuf(buf, BUFFER_TYPES::bhkSimpleShapePhantomBufType, bhkSimpleShapePhantomBuf);

    std::vector<uint32_t> ch;
    theBody->GetChildIndices(ch);
    buf->childCount = uint16_t(ch.size());
    buf->shapeID = theBody->shapeRef.index;
    buf->collisionFilter_layer = theBody->collisionFilter.layer;
    buf->collisionFilter_flags = theBody->collisionFilter.flagsAndParts;
    buf->collisionFilter_group = theBody->collisionFilter.group;
    buf->broadPhaseType = theBody->broadPhaseType;
    buf->prop_data = theBody->prop.data;
    buf->prop_size = theBody->prop.size;
    buf->prop_flags = theBody->prop.capacityAndFlags;
    buf->transform = theBody->transform;

    return 0;
}


NIFLY_API int getRigidBodyConstraints(void* nifref, uint32_t nodeIndex, uint32_t* idList, int buflen)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkRigidBody* rb = hdr->GetBlock<bhkRigidBody>(nodeIndex);

    CheckID(rb);

    std::vector<uint32_t> constraintList;
    for (int i = 0; i < buflen; i++) {
        rb->constraintRefs.GetIndices(constraintList);
        idList[i] = constraintList[i];
    }

    return int(constraintList.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int getRagdollConstraint(void* nifref, uint32_t nodeIndex, void* inbuf)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkRagdollConstraint* rd = hdr->GetBlock<bhkRagdollConstraint>(nodeIndex);
    bhkRagdollConstraintBuf* buf = static_cast<bhkRagdollConstraintBuf*>(inbuf);

    CheckID(rd);
    CheckBuf(buf, BUFFER_TYPES::bhkRagdollConstraintBufType, bhkRagdollConstraintBuf);

    buf->entityCount = rd->entityRefs.GetSize();
    buf->priority = rd->priority;
    buf->twistA = rd->ragdoll.twistA;
    buf->planeA = rd->ragdoll.planeA;
    buf->motorA = rd->ragdoll.motorA;
    buf->pivotA = rd->ragdoll.pivotA;
    buf->twistB = rd->ragdoll.twistB;
    buf->planeB = rd->ragdoll.planeB;
    buf->motorB = rd->ragdoll.motorB;
    buf->pivotB = rd->ragdoll.pivotB;
    buf->coneMaxAngle = rd->ragdoll.coneMaxAngle;
    buf->planeMinAngle = rd->ragdoll.planeMinAngle;
    buf->planeMaxAngle = rd->ragdoll.planeMaxAngle;
    buf->twistMinAngle = rd->ragdoll.twistMinAngle;
    buf->twistMaxAngle = rd->ragdoll.twistMaxAngle;
    buf->maxFriction = rd->ragdoll.maxFriction;
    buf->motorType = rd->ragdoll.motorDesc.motorType;
    buf->positionConstraint_tau = rd->ragdoll.motorDesc.motorPosition.tau;
    buf->positionConstraint_damping = rd->ragdoll.motorDesc.motorPosition.damping;
    buf->positionConstraint_propRV = rd->ragdoll.motorDesc.motorPosition.proportionalRecoveryVelocity;
    buf->positionConstraint_constRV = rd->ragdoll.motorDesc.motorPosition.constantRecoveryVelocity;
    buf->velocityConstraint_tau = rd->ragdoll.motorDesc.motorVelocity.tau;
    buf->velocityConstraint_velocityTarget = rd->ragdoll.motorDesc.motorVelocity.velocityTarget;
    buf->velocityConstraint_useVTFromCT = rd->ragdoll.motorDesc.motorVelocity.useVelocityTargetFromConstraintTargets;
    buf->springDamp_springConstant = rd->ragdoll.motorDesc.motorSpringDamper.springConstant;
    buf->springDamp_springDamping = rd->ragdoll.motorDesc.motorSpringDamper.springDamping;

    return 0;
}

NIFLY_API int getRagdollEntities(void* nifref, uint32_t nodeIndex, uint32_t* idList, int buflen)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkRagdollConstraint* rd = hdr->GetBlock<bhkRagdollConstraint>(nodeIndex);

    CheckID(rd);

    std::vector<uint32_t> entityList;
    for (int i = 0; i < buflen; i++) {
        rd->entityRefs.GetIndices(entityList);
        idList[i] = entityList[i];
    }

    return int(entityList.size());
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

void addCollisionChild(NifFile* nif, uint32_t parent, uint32_t childID) {
    /* Make the child the sub-shape of the parent collision shape thing. */
    if (parent == NIF_NPOS) return;

    NiHeader* hdr = &nif->GetHeader();
    bhkRigidBody* rb = hdr->GetBlock<bhkRigidBody>(parent);
    if (rb) {
        rb->shapeRef.index = childID;
        return;
    }

    bhkWorldObject* wo = hdr->GetBlock<bhkWorldObject>(parent);
    if (wo) {
        wo->shapeRef.index = childID;
    }

    bhkNiCollisionObject* co = hdr->GetBlock<bhkNiCollisionObject>(parent);
    if (co) {
        co->bodyRef.index = childID;
    }

    bhkConvexTransformShape* cts = hdr->GetBlock<bhkConvexTransformShape>(parent);
    if (cts) {
        cts->shapeRef.index = childID;
        return;
    }

    bhkListShape* ls = hdr->GetBlock<bhkListShape>(parent);
    if (ls) {
        ls->subShapeRefs.AddBlockRef(childID);
        return;
    }
}

NIFLY_API int getCollConvexVertsShapeProps(void* nifref, uint32_t nodeIndex, void* buffer)
/*
    Return the collision shape details. Return value = 1 if the node is a known collision shape,
    0 if not
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKConvexVertsShapeBuf* buf = static_cast<BHKConvexVertsShapeBuf*>(buffer);
    bhkConvexVerticesShape* sh = hdr->GetBlock<bhkConvexVerticesShape>(nodeIndex);

    CheckID(sh);
    CheckBuf(buf, BUFFER_TYPES::bhkConvexVerticesShapeBufType, BHKConvexVertsShapeBuf);

    buf->material = sh->GetMaterial();
    buf->radius = sh->radius;
    buf->vertsProp_data = sh->vertsProp.data;
    buf->vertsProp_size = sh->vertsProp.size;
    buf->vertsProp_flags = sh->vertsProp.capacityAndFlags;
    buf->normalsProp_data = sh->normalsProp.data;
    buf->normalsProp_size = sh->normalsProp.size;
    buf->normalsProp_flags = sh->normalsProp.capacityAndFlags;
    buf->vertsCount = sh->verts.size();
    buf->normalsCount = sh->normals.size();

    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};

int addCollConvexVertsShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKConvexVertsShapeBuf* buf = static_cast<BHKConvexVertsShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkConvexVerticesShape>();
    sh->SetMaterial(buf->material);
    sh->radius = buf->radius;
    int newid = nif->GetHeader().AddBlock(std::move(sh));
    addCollisionChild(nif, parent, newid);
    return newid;
};

NIFLY_API int setCollConvexVerts(
        void* nifref, int id, float* verts, int vertcount, float* normals, int normcount) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkConvexVerticesShape* sh = hdr->GetBlock<bhkConvexVerticesShape>(id);

    CheckID(sh);

    for (int i = 0; i < vertcount * 4; i += 4) {
        Vector4 v = Vector4(verts[i], verts[i + 1], verts[i + 2], verts[i + 3]);
        sh->verts.push_back(v);
    };
    for (int i = 0; i < normcount * 4; i += 4) {
        Vector4 n = Vector4(normals[i], normals[i + 1], normals[i + 2], normals[i + 3]);
        sh->normals.push_back(n);
    }

    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};

NIFLY_API int getCollShapeVerts(void* nifref, int nodeIndex, float* buf, int buflen)
/*
    Return the collision shape vertices. Return number of vertices in shape. *buf may be null.
    buflen = number of verts the buffer can receive, so buf must be 4x this size.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    int vertCount = 0;

    nifly::bhkConvexVerticesShape* sh = hdr.GetBlock<bhkConvexVerticesShape>(nodeIndex);

    if (sh) {
        vertCount = sh->verts.size();
        for (int i = 0, j = 0; i < vertCount && j < buflen*4; i++) {
            buf[j++] = sh->verts[i].x;
            buf[j++] = sh->verts[i].y;
            buf[j++] = sh->verts[i].z;
            buf[j++] = sh->verts[i].w;
        };
        return vertCount;
    }
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getCollShapeNormals(void* nifref, int nodeIndex, float* buf, int buflen)
/*
    Return the collision shape vertices. Return number of vertices in shape. *buf may be null.
    buflen = number of verts the buffer can receive, so buf must be 4x this size.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    int vertCount = 0;

    nifly::bhkConvexVerticesShape* sh = hdr.GetBlock<bhkConvexVerticesShape>(nodeIndex);

    if (sh) {
        vertCount = sh->normals.size();
        for (int i = 0, j = 0; i < vertCount && j < buflen*4; i++) {
            buf[j++] = sh->normals[i].x;
            buf[j++] = sh->normals[i].y;
            buf[j++] = sh->normals[i].z;
            buf[j++] = sh->normals[i].w;
        };
        return vertCount;
    }
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// ── bhkMoppBvTreeShape ──────────────────────────────────────────────────────

int getCollMoppShapeProps(void* nifref, uint32_t nodeIndex, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* sh = hdr->GetBlock<bhkMoppBvTreeShape>(nodeIndex);
    BHKMoppBvTreeShapeBuf* buf = static_cast<BHKMoppBvTreeShapeBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::bhkMoppBvTreeShapeBufType, BHKMoppBvTreeShapeBuf);
    CheckID(sh);

    buf->shapeID = sh->shapeRef.index;
    buf->buildType = sh->buildType;
    return 0;
}

NIFLY_API int getCollMoppCodeLen(void* nifref, int blockID) {
    NIFLY_GUARD_BEGIN
    /* Return the MOPP bytecode length. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    auto* sh = nif->GetHeader().GetBlock<bhkMoppBvTreeShape>(blockID);
    if (!sh) return 0;
    return (int)sh->data.size();
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getCollMoppCode(void* nifref, int blockID,
                               float* originXYZ, float* scaleOut,
                               uint8_t* moppBuf, int bufLen) {
    NIFLY_GUARD_BEGIN
    /* Read MOPP bytecode, origin and scale from a bhkMoppBvTreeShape.
       Returns number of bytes copied. originXYZ must hold 3 floats.
       moppBuf may be null (just returns length). */
    NifFile* nif = static_cast<NifFile*>(nifref);
    auto* sh = nif->GetHeader().GetBlock<bhkMoppBvTreeShape>(blockID);
    if (!sh) return 0;

    if (originXYZ) {
        originXYZ[0] = sh->offset.x;
        originXYZ[1] = sh->offset.y;
        originXYZ[2] = sh->offset.z;
    }
    if (scaleOut) {
        *scaleOut = sh->offset.w;  // Havok quantisation scale stored in offset.w
    }
    int len = (int)sh->data.size();
    if (moppBuf) {
        int toCopy = (len < bufLen) ? len : bufLen;
        for (int i = 0; i < toCopy; i++)
            moppBuf[i] = sh->data[i];
    }
    return len;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// ── bhkPackedNiTriStripsShape ───────────────────────────────────────────────

int getCollPackedStripsShapeProps(void* nifref, uint32_t nodeIndex, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* sh = hdr->GetBlock<bhkPackedNiTriStripsShape>(nodeIndex);
    BHKPackedNiTriStripsShapeBuf* buf = static_cast<BHKPackedNiTriStripsShapeBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::bhkPackedNiTriStripsShapeBufType, BHKPackedNiTriStripsShapeBuf);
    CheckID(sh);

    buf->radius = sh->radius;
    buf->dataID = sh->dataRef.index;
    buf->material = sh->subPartData.size() > 0 ? sh->subPartData[0].material : 0;
    return 0;
}

NIFLY_API int getCollPackedStripsShapeVerts(void* nifref, int dataIndex, float* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /* Return verts from hkPackedNiTriStripsData. Returns vertex count; buf may be null.
       buflen = number of verts the buffer can receive, so buf must be 3x this size. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader& hdr = nif->GetHeader();
    auto* data = hdr.GetBlock<hkPackedNiTriStripsData>(dataIndex);
    if (!data) return 0;

    int count = (int)data->compressedVertData.size();
    if (buf) {
        for (int i = 0, j = 0; i < count && j < buflen * 3; i++) {
            buf[j++] = data->compressedVertData[i].x;
            buf[j++] = data->compressedVertData[i].y;
            buf[j++] = data->compressedVertData[i].z;
        }
    }
    return count;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getCollPackedStripsShapeTris(void* nifref, int dataIndex, uint16_t* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /* Return triangles from hkPackedNiTriStripsData. Returns triangle count; buf may be null.
       buflen = number of tris the buffer can receive, so buf must be 3x this size. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader& hdr = nif->GetHeader();
    auto* data = hdr.GetBlock<hkPackedNiTriStripsData>(dataIndex);
    if (!data) return 0;

    int count;
    if (data->triNormData.size() > 0) {
        count = (int)data->triNormData.size();
        if (buf) {
            for (int i = 0, j = 0; i < count && j < buflen * 3; i++) {
                buf[j++] = data->triNormData[i].tri.p1;
                buf[j++] = data->triNormData[i].tri.p2;
                buf[j++] = data->triNormData[i].tri.p3;
            }
        }
    }
    else {
        count = (int)data->triData.size();
        if (buf) {
            for (int i = 0, j = 0; i < count && j < buflen * 3; i++) {
                buf[j++] = data->triData[i].tri.p1;
                buf[j++] = data->triData[i].tri.p2;
                buf[j++] = data->triData[i].tri.p3;
            }
        }
    }
    return count;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// ── bhkCompressedMeshShape (Skyrim SE) ──────────────────────────────────────

int getCollCompressedMeshShapeProps(void* nifref, uint32_t nodeIndex, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* sh = hdr->GetBlock<bhkCompressedMeshShape>(nodeIndex);
    BHKCompressedMeshShapeBuf* buf = static_cast<BHKCompressedMeshShapeBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::bhkCompressedMeshShapeBufType, BHKCompressedMeshShapeBuf);
    CheckID(sh);

    buf->radius = sh->radius;
    buf->dataID = sh->dataRef.index;
    buf->userData = sh->userData;
    buf->unkFloat = sh->unkFloat;
    buf->targetID = sh->targetRef.index;

    auto* data = hdr->GetBlock<bhkCompressedMeshShapeData>(sh->dataRef.index);
    if (data) {
        buf->bitsPerIndex = data->bitsPerIndex;
        buf->bitsPerWIndex = data->bitsPerWIndex;
        buf->maskIndex = data->maskIndex;
        buf->maskWIndex = data->maskWIndex;
        buf->error = data->error;
        buf->materialType = data->materialType;
    }
    return 0;
}

NIFLY_API int getCollCompressedMeshShapeVerts(void* nifref, int dataIndex, float* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /* Return verts from bhkCompressedMeshShapeData (bigVerts + chunk verts).
       Returns total vertex count; buf may be null.
       BigVerts come first as x,y,z triples, then chunk verts (dequantised). */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader& hdr = nif->GetHeader();
    auto* data = hdr.GetBlock<bhkCompressedMeshShapeData>(dataIndex);
    if (!data) return 0;

    int total = (int)data->bigVerts.size();
    for (auto& chunk : data->chunks)
        total += (int)chunk.verts.size() / 3;

    if (!buf) return total;

    int j = 0;
    // BigVerts (already float Vector4, use xyz)
    for (auto& v : data->bigVerts) {
        if (j + 3 > buflen * 3) break;
        buf[j++] = v.x;
        buf[j++] = v.y;
        buf[j++] = v.z;
    }
    // Chunk verts: dequantise from uint16 using chunk translation
    for (auto& chunk : data->chunks) {
        int nv = (int)chunk.verts.size() / 3;
        for (int i = 0; i < nv; i++) {
            if (j + 3 > buflen * 3) break;
            float x = chunk.verts[i * 3 + 0] / 1000.0f + chunk.translation.x;
            float y = chunk.verts[i * 3 + 1] / 1000.0f + chunk.translation.y;
            float z = chunk.verts[i * 3 + 2] / 1000.0f + chunk.translation.z;
            buf[j++] = x;
            buf[j++] = y;
            buf[j++] = z;
        }
    }
    return total;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getCollCompressedMeshShapeTris(void* nifref, int dataIndex, uint32_t* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /* Return triangles from bhkCompressedMeshShapeData.
       BigTris come first, then chunk tris (decomposed from triangle strips).
       Chunk tris use indices offset by (bigVertCount + prior chunk verts).
       Indices are uint32 because total vertex count can exceed 65535. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader& hdr = nif->GetHeader();
    auto* data = hdr.GetBlock<bhkCompressedMeshShapeData>(dataIndex);
    if (!data) return 0;

    // Count triangles: bigTris + chunk strip tris
    int numBigTris = (int)data->bigTris.size();
    int numChunkTris = 0;
    for (auto& chunk : data->chunks) {
        int idx = 0;
        for (int s = 0; s < (int)chunk.strips.size(); s++) {
            int stripLen = chunk.strips[s];
            if (stripLen >= 3)
                numChunkTris += stripLen - 2;
            idx += stripLen;
        }
        // Any remaining indices after strips are flat triangles
        int remaining = (int)chunk.indices.size() - idx;
        if (remaining > 0)
            numChunkTris += remaining / 3;
    }
    int total = numBigTris + numChunkTris;

    if (!buf) return total;

    int j = 0;
    for (auto& bt : data->bigTris) {
        if (j + 3 > buflen * 3) break;
        buf[j++] = bt.triangle1;
        buf[j++] = bt.triangle2;
        buf[j++] = bt.triangle3;
    }
    uint32_t vertOffset = (uint32_t)data->bigVerts.size();
    for (auto& chunk : data->chunks) {
        uint32_t nv = (uint32_t)chunk.verts.size() / 3;
        int idx = 0;
        // Decompose triangle strips
        for (int s = 0; s < (int)chunk.strips.size(); s++) {
            int stripLen = chunk.strips[s];
            for (int k = 0; k + 2 < stripLen; k++) {
                if (j + 3 > buflen * 3) break;
                uint32_t a = chunk.indices[idx + k];
                uint32_t b = chunk.indices[idx + k + 1];
                uint32_t c = chunk.indices[idx + k + 2];
                if (k & 1) {
                    // Odd triangle: flip winding
                    buf[j++] = a + vertOffset;
                    buf[j++] = c + vertOffset;
                    buf[j++] = b + vertOffset;
                } else {
                    buf[j++] = a + vertOffset;
                    buf[j++] = b + vertOffset;
                    buf[j++] = c + vertOffset;
                }
            }
            idx += stripLen;
        }
        // Any remaining indices after strips are flat triangles
        int remaining = (int)chunk.indices.size() - idx;
        for (int i = 0; i + 2 < remaining; i += 3) {
            if (j + 3 > buflen * 3) break;
            buf[j++] = (uint32_t)chunk.indices[idx + i] + vertOffset;
            buf[j++] = (uint32_t)chunk.indices[idx + i + 1] + vertOffset;
            buf[j++] = (uint32_t)chunk.indices[idx + i + 2] + vertOffset;
        }
        vertOffset += nv;
    }
    return total;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getCollCompressedMeshTriMaterials(void* nifref, int dataIndex, uint32_t* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    /* Return one HavokMaterial (uint32) per triangle, same order as getCollCompressedMeshShapeTris.
       BigTris first (material stored directly), then chunk tris (resolved via matIndex → materials[]). */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader& hdr = nif->GetHeader();
    auto* data = hdr.GetBlock<bhkCompressedMeshShapeData>(dataIndex);
    if (!data) return 0;

    int numBigTris = (int)data->bigTris.size();
    int numChunkTris = 0;
    for (auto& chunk : data->chunks) {
        int idx = 0;
        for (int s = 0; s < (int)chunk.strips.size(); s++) {
            int stripLen = chunk.strips[s];
            if (stripLen >= 3)
                numChunkTris += stripLen - 2;
            idx += stripLen;
        }
        int remaining = (int)chunk.indices.size() - idx;
        if (remaining > 0)
            numChunkTris += remaining / 3;
    }
    int total = numBigTris + numChunkTris;

    if (!buf) return total;

    int j = 0;
    for (auto& bt : data->bigTris) {
        if (j >= buflen) break;
        // bt.material is an index into the materials array
        uint32_t mat = 0;
        if (bt.material < data->materials.size())
            mat = data->materials[bt.material].material;
        buf[j++] = mat;
    }
    for (auto& chunk : data->chunks) {
        uint32_t mat = 0;
        if (chunk.matIndex < data->materials.size())
            mat = data->materials[chunk.matIndex].material;
        int idx = 0;
        for (int s = 0; s < (int)chunk.strips.size(); s++) {
            int stripLen = chunk.strips[s];
            for (int k = 0; k + 2 < stripLen; k++) {
                if (j >= buflen) break;
                buf[j++] = mat;
            }
            idx += stripLen;
        }
        int remaining = (int)chunk.indices.size() - idx;
        for (int i = 0; i + 2 < remaining; i += 3) {
            if (j >= buflen) break;
            buf[j++] = mat;
        }
    }
    return total;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// ── MOPP / CompressedMesh / PackedStrips CREATORS ──────────────────────────

int addCollMoppShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    /* Create a bhkMoppBvTreeShape. buf->shapeID is the child shape block ID. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKMoppBvTreeShapeBuf* buf = static_cast<BHKMoppBvTreeShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkMoppBvTreeShape>();
    sh->shapeRef.index = buf->shapeID;
    sh->buildType = buf->buildType;
    int newid = hdr->AddBlock(std::move(sh));
    addCollisionChild(nif, parent, newid);
    return newid;
}

NIFLY_API int setCollMoppCode(void* nifref, int blockID,
                               float* originXYZ, float scale,
                               uint8_t* moppBytes, int moppLen,
                               uint8_t buildType) {
    NIFLY_GUARD_BEGIN
    /* Set MOPP bytecode, origin, scale, and buildType on an existing bhkMoppBvTreeShape. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* sh = hdr->GetBlock<bhkMoppBvTreeShape>(blockID);
    CheckID(sh);

    // offset.xyz = MOPP origin; offset.w = Havok quantisation scale
    // (254*256*256 / largest_dim).  The 'scale' parameter from the caller
    // carries this value; the NIF 'scale' field is always 1.0.
    sh->offset = Vector4(originXYZ[0], originXYZ[1], originXYZ[2], scale);
    sh->scale = 1.0f;
    sh->buildType = buildType;
    sh->data.clear();
    sh->data.resize(moppLen);
    for (int i = 0; i < moppLen; i++)
        sh->data[i] = moppBytes[i];
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int addCollCompressedMeshShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    /* Create a bhkCompressedMeshShape. Links to parent (rigid body). */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKCompressedMeshShapeBuf* buf = static_cast<BHKCompressedMeshShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkCompressedMeshShape>();
    sh->radius = buf->radius;
    sh->radius2 = buf->radius;
    sh->userData = buf->userData;
    sh->unkFloat = buf->unkFloat;
    sh->targetRef.index = buf->targetID;

    // Create the data block and link it
    auto dataBlock = std::make_unique<bhkCompressedMeshShapeData>();
    dataBlock->bitsPerIndex = buf->bitsPerIndex;
    dataBlock->bitsPerWIndex = buf->bitsPerWIndex;
    dataBlock->maskIndex = buf->maskIndex;
    dataBlock->maskWIndex = buf->maskWIndex;
    dataBlock->error = buf->error;
    dataBlock->materialType = buf->materialType;
    int dataID = hdr->AddBlock(std::move(dataBlock));
    sh->dataRef.index = dataID;

    int newid = hdr->AddBlock(std::move(sh));
    // For MOPP shapes, the parent links to MOPP, MOPP links to this shape.
    // If parent is a MOPP, set its shapeRef. Otherwise use addCollisionChild.
    auto* moppParent = hdr->GetBlock<bhkMoppBvTreeShape>(parent);
    if (moppParent) {
        moppParent->shapeRef.index = newid;
    } else {
        addCollisionChild(nif, parent, newid);
    }
    return newid;
}

NIFLY_API int getCollCompressedMeshShapeDataID(void* nifref, int shapeID) {
    NIFLY_GUARD_BEGIN
    /* Return the data block ID for a bhkCompressedMeshShape. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* sh = hdr->GetBlock<bhkCompressedMeshShape>(shapeID);
    if (!sh) return NIF_NPOS;
    return sh->dataRef.index;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


NIFLY_API int setCollCompressedMeshBigVerts(void* nifref, int dataID,
                                             float* verts, int vertCount) {
    NIFLY_GUARD_BEGIN
    /* Set the bigVerts array. verts is xyz triples (3 floats per vert). */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* data = hdr->GetBlock<bhkCompressedMeshShapeData>(dataID);
    CheckID(data);

    data->bigVerts.clear();
    for (int i = 0; i < vertCount; i++) {
        Vector4 v(verts[i * 3], verts[i * 3 + 1], verts[i * 3 + 2], 0.0f);
        data->bigVerts.push_back(v);
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int setCollCompressedMeshBigTris(void* nifref, int dataID,
                                            uint16_t* tris, uint32_t* materials,
                                            int triCount) {
    NIFLY_GUARD_BEGIN
    /* Set the bigTris array. tris is index triples, materials is per-tri material. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* data = hdr->GetBlock<bhkCompressedMeshShapeData>(dataID);
    CheckID(data);

    data->bigTris.clear();
    for (int i = 0; i < triCount; i++) {
        bhkCMSDBigTris bt;
        bt.triangle1 = tris[i * 3];
        bt.triangle2 = tris[i * 3 + 1];
        bt.triangle3 = tris[i * 3 + 2];
        bt.material = materials ? materials[i] : 0;
        bt.weldingInfo = 0;
        data->bigTris.push_back(bt);
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int addCollCompressedMeshChunk(void* nifref, int dataID,
                                          float* translation,
                                          uint16_t* chunkVerts, int numVerts,
                                          uint16_t* indices, int numIndices,
                                          uint16_t* stripLengths, int numStrips,
                                          uint32_t matIndex) {
    NIFLY_GUARD_BEGIN
    /* Add one chunk to the bhkCompressedMeshShapeData.
       chunkVerts: uint16 xyz triples (3 * numVerts entries).
       indices: triangle strip + flat indices (numIndices entries).
       stripLengths: length of each strip (numStrips entries).
       Returns chunk index. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* data = hdr->GetBlock<bhkCompressedMeshShapeData>(dataID);
    CheckID(data);

    bhkCMSDChunk chunk;
    chunk.translation = Vector4(translation[0], translation[1], translation[2], translation[3]);
    chunk.matIndex = matIndex;
    chunk.reference = 65535;
    chunk.transformIndex = 65535;

    for (int i = 0; i < numVerts * 3; i++) {
        uint16_t v = chunkVerts[i];
        chunk.verts.push_back(v);
    }
    for (int i = 0; i < numIndices; i++) {
        uint16_t idx = indices[i];
        chunk.indices.push_back(idx);
    }
    for (int i = 0; i < numStrips; i++) {
        uint16_t sl = stripLengths[i];
        chunk.strips.push_back(sl);
    }
    // Welding info array must exist or CK crashes (null deref in hkpTriangleShape).
    // Zeroed values are fine — the engine handles collision correctly without
    // real welding data (verified by binary-patching vanilla files).
    uint16_t zero = 0;
    for (int i = 0; i < numIndices; i++) {
        chunk.weldingInfo.push_back(zero);
    }

    int chunkIdx = (int)data->chunks.size();
    data->chunks.push_back(chunk);
    return chunkIdx;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int setCollCompressedMeshAABB(void* nifref, int dataID,
                                         float* bmin, float* bmax) {
    NIFLY_GUARD_BEGIN
    /* Set the AABB bounds on a bhkCompressedMeshShapeData. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* data = hdr->GetBlock<bhkCompressedMeshShapeData>(dataID);
    CheckID(data);

    data->aabbBoundMin = Vector4(bmin[0], bmin[1], bmin[2], 0.0f);
    data->aabbBoundMax = Vector4(bmax[0], bmax[1], bmax[2], 0.0f);
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int setCollCompressedMeshMaterials(void* nifref, int dataID,
                                              uint32_t* materials, uint32_t* layers, int count) {
    NIFLY_GUARD_BEGIN
    /* Set the materials array on a bhkCompressedMeshShapeData.
       Each entry is a (HavokMaterial, HavokFilter) pair. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* data = hdr->GetBlock<bhkCompressedMeshShapeData>(dataID);
    CheckID(data);

    data->materials.clear();
    for (int i = 0; i < count; i++) {
        bhkCMSDMaterial m;
        m.material = materials[i];
        m.layer.layer = layers ? layers[i] : 1;  // default OL_STATIC
        data->materials.push_back(m);
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// ── bhkPackedNiTriStripsShape creators ──

int addCollPackedStripsShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    /* Create a bhkPackedNiTriStripsShape with its data block. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKPackedNiTriStripsShapeBuf* buf = static_cast<BHKPackedNiTriStripsShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkPackedNiTriStripsShape>();
    sh->radius = buf->radius;

    // Create the data block and link it
    auto dataBlock = std::make_unique<hkPackedNiTriStripsData>();
    int dataID = hdr->AddBlock(std::move(dataBlock));
    sh->dataRef.index = dataID;

    // Set subPartData with one entry
    hkSubPartData spd;
    spd.material = buf->material;
    spd.numVerts = 0; // will be set by setCollPackedStripsVerts
    sh->subPartData.push_back(spd);

    int newid = hdr->AddBlock(std::move(sh));
    // Link to parent (MOPP or rigid body)
    auto* moppParent = hdr->GetBlock<bhkMoppBvTreeShape>(parent);
    if (moppParent) {
        moppParent->shapeRef.index = newid;
    } else {
        addCollisionChild(nif, parent, newid);
    }
    return newid;
}

NIFLY_API int getCollPackedStripsDataID(void* nifref, int shapeID) {
    NIFLY_GUARD_BEGIN
    /* Return the data block ID for a bhkPackedNiTriStripsShape. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* sh = hdr->GetBlock<bhkPackedNiTriStripsShape>(shapeID);
    if (!sh) return NIF_NPOS;
    return sh->dataRef.index;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int setCollPackedStripsVerts(void* nifref, int dataID,
                                        float* verts, int vertCount) {
    NIFLY_GUARD_BEGIN
    /* Set vertices on hkPackedNiTriStripsData. verts is xyz triples. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* data = hdr->GetBlock<hkPackedNiTriStripsData>(dataID);
    CheckID(data);

    data->compressedVertData.clear();
    for (int i = 0; i < vertCount; i++) {
        Vector3 v(verts[i * 3], verts[i * 3 + 1], verts[i * 3 + 2]);
        data->compressedVertData.push_back(v);
    }
    data->numVerts = vertCount;
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int setCollPackedStripsTris(void* nifref, int dataID,
                                       uint16_t* tris, int triCount,
                                       float* normals) {
    NIFLY_GUARD_BEGIN
    /* Set triangles on hkPackedNiTriStripsData.
       tris: index triples (3 * triCount entries).
       normals: optional per-tri normal xyz triples (3 * triCount), or null. */
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    auto* data = hdr->GetBlock<hkPackedNiTriStripsData>(dataID);
    CheckID(data);

    data->triData.clear();
    data->triNormData.clear();

    if (normals) {
        for (int i = 0; i < triCount; i++) {
            hkTriangleNormalData tnd;
            tnd.tri.p1 = tris[i * 3];
            tnd.tri.p2 = tris[i * 3 + 1];
            tnd.tri.p3 = tris[i * 3 + 2];
            tnd.weldingInfo = 0;
            tnd.normal = Vector3(normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]);
            data->triNormData.push_back(tnd);
        }
        data->keyCount = triCount;
    } else {
        for (int i = 0; i < triCount; i++) {
            hkTriangleData td;
            td.tri.p1 = tris[i * 3];
            td.tri.p2 = tris[i * 3 + 1];
            td.tri.p3 = tris[i * 3 + 2];
            td.weldingInfo = 0;
            data->triData.push_back(td);
        }
        data->keyCount = triCount;
    }
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// ── End MOPP/CompressedMesh/PackedStrips creators ──────────────────────────

int getCollBoxShapeProps(void* nifref, uint32_t nodeIndex, void* inbuf)
/*
    Return the collision shape details. Return value = 1 if the node is a known collision shape,
    0 if not
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::bhkBoxShape* sh = hdr->GetBlock<bhkBoxShape>(nodeIndex);
    bhkBoxShapeBuf* buf = static_cast<bhkBoxShapeBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::bhkBoxShapeBufType, bhkBoxShapeBuf);

    if (!sh) {
        niflydll::LogWrite("getCollBoxShapeProps given wrong type of block");
        return 2;
    }

    buf->material = sh->GetMaterial();
    buf->radius = sh->radius;
    buf->dimensions_x = sh->dimensions.x;
    buf->dimensions_y = sh->dimensions.y;
    buf->dimensions_z = sh->dimensions.z;
    return 0;
}

int addCollBoxShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkBoxShapeBuf* buf = static_cast<bhkBoxShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkBoxShape>();
    sh->SetMaterial(buf->material);
    sh->radius = buf->radius;
    sh->dimensions.x = buf->dimensions_x;
    sh->dimensions.y = buf->dimensions_y;
    sh->dimensions.z = buf->dimensions_z;
    int newid = hdr->AddBlock(std::move(sh));

    addCollisionChild(nif, parent, newid);

    return newid;
};

NIFLY_API int getCollListShapeProps(void* nifref, uint32_t nodeIndex, void* buffer)
/*
    Return the collision shape details. Return value = 1 if the node is a known collision shape,
    0 if not
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKListShapeBuf* buf = static_cast<BHKListShapeBuf*>(buffer);
    nifly::bhkListShape* sh = hdr->GetBlock<bhkListShape>(nodeIndex);

    CheckID(sh);
    CheckBuf(buf, BUFFER_TYPES::bhkListShapeBufType, BHKListShapeBuf);

    buf->material = sh->GetMaterial();
    buf->childShape_data = sh->childShapeProp.data;
    buf->childShape_size = sh->childShapeProp.size;
    buf->childShape_flags = sh->childShapeProp.capacityAndFlags;
    buf->childFilter_data = sh->childFilterProp.data;
    buf->childFilter_size = sh->childFilterProp.size;
    buf->childFilter_flags = sh->childFilterProp.capacityAndFlags;

    std::vector<uint32_t> children;
    sh->GetChildIndices(children);
    buf->childCount = uint32_t(children.size());
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getCollListShapeChildren(void* nifref, int nodeIndex, uint32_t* buf, int buflen)
/*
    Return the collision shape children.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    int childCount = 0;

    nifly::bhkListShape* sh = hdr.GetBlock<bhkListShape>(nodeIndex);

    if (sh) {
        std::vector<uint32_t> children;
        sh->GetChildIndices(children);
        childCount = int(children.size());
        for (int i = 0; i < childCount && i < buflen; i++) {
            buf[i] = children[i];
        };
        return childCount;
    }
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int addCollListShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKListShapeBuf* buf = static_cast<BHKListShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkListShape>();
    sh->SetMaterial(buf->material);
    sh->childShapeProp.data = buf->childShape_data;
    sh->childShapeProp.size = buf->childShape_size;
    sh->childShapeProp.capacityAndFlags = buf->childShape_flags;
    sh->childFilterProp.data = buf->childFilter_data;
    sh->childFilterProp.size = buf->childFilter_size;
    sh->childFilterProp.capacityAndFlags = buf->childFilter_flags;
    int newid = nif->GetHeader().AddBlock(std::move(sh));

    addCollisionChild(nif, parent, newid);

    return newid;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};

NIFLY_API void addCollListChild(void* nifref, const uint32_t id, uint32_t child_id) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkListShape* collList = hdr->GetBlock<bhkListShape>(id);

   collList->subShapeRefs.AddBlockRef(child_id);
    NIFLY_GUARD_END_VOID
};

int addSimpleShapePhantom(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkSimpleShapePhantomBuf* buf = static_cast<bhkSimpleShapePhantomBuf*>(buffer);

    CheckBuf(buf, BUFFER_TYPES::bhkSimpleShapePhantomBufType, bhkSimpleShapePhantomBuf);

    auto sh = std::make_unique<bhkSimpleShapePhantom>();
    sh->shapeRef.index = buf->shapeID;
    sh->collisionFilter.layer = buf->collisionFilter_layer;
    sh->collisionFilter.flagsAndParts = buf->collisionFilter_flags;
    sh->collisionFilter.group = buf->collisionFilter_group;
    sh->broadPhaseType = buf->broadPhaseType;
    sh->prop.data = buf->prop_data;
    sh->prop.size = buf->prop_size;
    sh->prop.capacityAndFlags = buf->prop_flags;
    sh->transform = buf->transform;

    int newid = hdr->AddBlock(std::move(sh));
    addCollisionChild(nif, parent, newid);

    return newid;
}

int addCollSphereShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkSphereShapeBuf* buf = static_cast<bhkSphereShapeBuf*>(buffer);

    CheckBuf(buf, BUFFER_TYPES::bhkSphereShapeBufType, bhkSphereShapeBuf);

    auto sh = std::make_unique<bhkSphereShape>();
    sh->SetMaterial(buf->material);
    sh->radius = buf->radius;

    int newid = hdr->AddBlock(std::move(sh));
    addCollisionChild(nif, parent, newid);

    return newid;
}

int addBlendCollisionObject(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkBlendCollisionObjectBuf* buf = static_cast<bhkBlendCollisionObjectBuf*>(buffer);

    CheckBuf(buf, BUFFER_TYPES::bhkBlendCollisionObjectBufType, bhkBlendCollisionObjectBuf);

    auto c = std::make_unique<bhkBlendCollisionObject>();
    c->bodyRef.index = buf->bodyID;
    c->targetRef.index = (parent != NIF_NPOS) ? parent : buf->targetID;
    c->flags = buf->flags;
    c->heirGain = buf->heirGain;
    c->velGain = buf->velGain;

    int newid = hdr->AddBlock(std::move(c));

    if (parent != NIF_NPOS) {
        NiNode* theTarget = hdr->GetBlock<NiNode>(parent);
        if (theTarget) theTarget->collisionRef.index = newid;
    }

    return newid;
}

int addRagdollConstraint(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkRagdollConstraintBuf* buf = static_cast<bhkRagdollConstraintBuf*>(buffer);

    CheckBuf(buf, BUFFER_TYPES::bhkRagdollConstraintBufType, bhkRagdollConstraintBuf);

    auto rd = std::make_unique<bhkRagdollConstraint>();
    rd->priority = buf->priority;
    rd->ragdoll.twistA = buf->twistA;
    rd->ragdoll.planeA = buf->planeA;
    rd->ragdoll.motorA = buf->motorA;
    rd->ragdoll.pivotA = buf->pivotA;
    rd->ragdoll.twistB = buf->twistB;
    rd->ragdoll.planeB = buf->planeB;
    rd->ragdoll.motorB = buf->motorB;
    rd->ragdoll.pivotB = buf->pivotB;
    rd->ragdoll.coneMaxAngle = buf->coneMaxAngle;
    rd->ragdoll.planeMinAngle = buf->planeMinAngle;
    rd->ragdoll.planeMaxAngle = buf->planeMaxAngle;
    rd->ragdoll.twistMinAngle = buf->twistMinAngle;
    rd->ragdoll.twistMaxAngle = buf->twistMaxAngle;
    rd->ragdoll.maxFriction = buf->maxFriction;
    rd->ragdoll.motorDesc.motorType = MotorType(buf->motorType);
    rd->ragdoll.motorDesc.motorPosition.tau = buf->positionConstraint_tau;
    rd->ragdoll.motorDesc.motorPosition.damping = buf->positionConstraint_damping;
    rd->ragdoll.motorDesc.motorPosition.proportionalRecoveryVelocity = buf->positionConstraint_propRV;
    rd->ragdoll.motorDesc.motorPosition.constantRecoveryVelocity = buf->positionConstraint_constRV;
    rd->ragdoll.motorDesc.motorVelocity.tau = buf->velocityConstraint_tau;
    rd->ragdoll.motorDesc.motorVelocity.velocityTarget = buf->velocityConstraint_velocityTarget;
    rd->ragdoll.motorDesc.motorVelocity.useVelocityTargetFromConstraintTargets = buf->velocityConstraint_useVTFromCT;
    rd->ragdoll.motorDesc.motorSpringDamper.springConstant = buf->springDamp_springConstant;
    rd->ragdoll.motorDesc.motorSpringDamper.springDamping = buf->springDamp_springDamping;

    int newid = hdr->AddBlock(std::move(rd));

    if (parent != NIF_NPOS) {
        bhkRigidBody* rb = hdr->GetBlock<bhkRigidBody>(parent);
        if (rb) rb->constraintRefs.AddBlockRef(newid);
    }

    return newid;
}

int getCollConvexTransformShapeProps(
    void* nifref, uint32_t nodeIndex, void* buffer)
/*
    Return the collision shape details. Return value = 1 if the node is a known collision shape,
    0 if not
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKConvexTransformShapeBuf* buf = static_cast<BHKConvexTransformShapeBuf*>(buffer);
    bhkConvexTransformShape* sh = hdr->GetBlock<bhkConvexTransformShape>(nodeIndex);

    CheckID(sh);
    CheckBuf(buf, BUFFER_TYPES::bhkConvexTransformShapeBufType, BHKConvexTransformShapeBuf);
    
    buf->shapeID = sh->shapeRef.index;
    buf->material = sh->material;
    buf->radius = sh->radius;
    for (int i = 0; i < 16; i++) {
        buf->xform[i] = sh->xform[i]; 
    };

    return 0;
}

int addCollConvexTransformShape(
        void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKConvexTransformShapeBuf* buf = static_cast<BHKConvexTransformShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkConvexTransformShape>();
    sh->material = buf->material;
    sh->radius = buf->radius;
    for (int i = 0; i < 16; i++) {
        sh->xform[i] = buf->xform[i];
    };

    int newid = nif->GetHeader().AddBlock(std::move(sh));
    addCollisionChild(nif, parent, newid);

    return newid;
};

NIFLY_API void setCollConvexTransformShapeChild(
        void* nifref, const uint32_t id, uint32_t child_id) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    bhkConvexTransformShape* cts = hdr.GetBlock<bhkConvexTransformShape>(id);

    cts->shapeRef.index = child_id; 
    NIFLY_GUARD_END_VOID
};

int getCollCapsuleShapeProps(void* nifref, uint32_t nodeIndex, void* buffer)
/*
    Return the collision shape details. 
    Return value = 0 if the node is a known collision shape, <>0 if not
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKCapsuleShapeBuf* buf = static_cast<BHKCapsuleShapeBuf*>(buffer);
    bhkCapsuleShape* sh = hdr->GetBlock<bhkCapsuleShape>(nodeIndex);

    CheckID(sh);
    CheckBuf(buf, BUFFER_TYPES::bhkCapsuleShapeBufType, BHKCapsuleShapeBuf);

    buf->material = sh->GetMaterial();
    buf->radius = sh->radius;
    buf->radius1 = sh->radius1;
    buf->radius2 = sh->radius2;
    for (int i = 0; i < 3; i++) buf->point1[i] = sh->point1[i];
    for (int i = 0; i < 3; i++) buf->point2[i] = sh->point2[i];

    return 0;
}

int getCollSphereShapeProps(void* nifref, uint32_t nodeIndex, void* buffer)
/*
    Return the collision shape details. 
    Return value = 0 if the node is a known collision shape, <>0 if not
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    bhkSphereShapeBuf* buf = static_cast<bhkSphereShapeBuf*>(buffer);
    bhkSphereShape* sh = hdr->GetBlock<bhkSphereShape>(nodeIndex);

    CheckID(sh);
    CheckBuf(buf, BUFFER_TYPES::bhkSphereShapeBufType, bhkSphereShapeBuf);

    buf->material = sh->GetMaterial();
    buf->radius = sh->radius;

    return 0;
}

int addCollCapsuleShape(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BHKCapsuleShapeBuf* buf = static_cast<BHKCapsuleShapeBuf*>(buffer);

    auto sh = std::make_unique<bhkCapsuleShape>();
    sh->SetMaterial(buf->material);
    sh->radius = buf->radius;
    sh->radius1 = buf->radius1;
    sh->radius2 = buf->radius2;
    for (int i = 0; i < 3; i++) sh->point1[i] = buf->point1[i];
    for (int i = 0; i < 3; i++) sh->point2[i] = buf->point2[i];
    
    int newid = nif->GetHeader().AddBlock(std::move(sh));

    addCollisionChild(nif, parent, newid);

    return newid;
};

/* ***************************** TRANSFORM OBJECTS ***************************** */

int getControllerManager(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiControllerManager* ncm = hdr->GetBlock<NiControllerManager>(id);
    NiControllerManagerBuf* buf = static_cast<NiControllerManagerBuf*>(inbuf);

    CheckID(ncm);

    CheckBuf(buf, BUFFER_TYPES::NiControllerManagerBufType, NiControllerManagerBuf);

    if (!ncm->nextControllerRef.IsEmpty())
        buf->nextControllerID = ncm->nextControllerRef.index;
    else
        buf->nextControllerID = NIF_NPOS;
    buf->flags = ncm->flags;
    buf->frequency = ncm->frequency;
    buf->phase = ncm->phase;
    buf->startTime = ncm->startTime;
    buf->stopTime = ncm->stopTime;
    buf->targetID = ncm->targetRef.index;
    buf->cumulative = ncm->cumulative;
    buf->controllerSequenceCount = ncm->controllerSequenceRefs.GetSize();
    buf->objectPaletteID = ncm->objectPaletteRef.index;

    return 0;
};

int addControllerManager(void* f, const char* name, void* inbuf, uint32_t parent) {
    /* Create a NiController Manager node. */
    NifFile* nif = static_cast<NifFile*>(f);
    NiHeader* hdr = &nif->GetHeader();
    NiControllerManagerBuf* buf = static_cast<NiControllerManagerBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::NiControllerManagerBufType, NiControllerManagerBuf);

    auto cm = std::make_unique<NiControllerManager>();
    cm->nextControllerRef.index = buf->nextControllerID;
    cm->flags = buf->flags;
    cm->frequency = buf->frequency;
    cm->phase = buf->phase;
    cm->startTime = buf->startTime;
    cm->stopTime = buf->stopTime;
    cm->cumulative = buf->cumulative;
    cm->objectPaletteRef.index = buf->objectPaletteID;
    cm->targetRef.index = buf->targetID;
    
    uint32_t newid = hdr->AddBlock(std::move(cm));

    if (buf->targetID != NIF_NPOS) {
        NiNode* target = hdr->GetBlock<NiNode>(buf->targetID);
        target->controllerRef.index = newid;
    }

    return newid;
};

NIFLY_API int getControllerManagerSeq(
    void* nifref,  int cmID, int buflen, uint32_t* seqptrs) 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiControllerManager* ncm = hdr.GetBlock<NiControllerManager>(cmID);
    int i = 0;
    for (auto& cs : ncm->controllerSequenceRefs) {
        if (i >= buflen) break;
        seqptrs[i++] = cs.index;
    }
    return ncm->controllerSequenceRefs.GetSize();
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


/* Return the sequences managed by a NiControllerManager, by ID. */
NIFLY_API int getControllerManagerSequences(
    void* nifref,  void* ncmref, int buflen, uint32_t* seqptrs) 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiControllerManager* ncm = static_cast<NiControllerManager*>(ncmref);
    int i = 0;
    for (auto& cs : ncm->controllerSequenceRefs) {
        if (i >= buflen) break;
        seqptrs[i++] = cs.index;
    }
    return ncm->controllerSequenceRefs.GetSize();
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


/* Return a controller sequence by ID. */
int getControllerSequence(void* nifref, uint32_t csID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiControllerSequence* cs = hdr.GetBlock< NiControllerSequence>(csID);
    NiControllerSequenceBuf* buf = static_cast<NiControllerSequenceBuf*>(inbuf);

    CheckID(cs);
    CheckBuf(buf, BUFFER_TYPES::NiControllerSequenceBufType, NiControllerSequenceBuf);

    buf->ID = csID;
    buf->nameID = cs->name.GetIndex();
    buf->arrayGrowBy = cs->arrayGrowBy;
    buf->controlledBlocksCount = cs->controlledBlocks.size();
    buf->weight = cs->weight;
    buf->textKeyID = cs->textKeyRef.IsEmpty() ? NIF_NPOS : cs->textKeyRef.index;
    buf->cycleType = cs->cycleType;
    buf->frequency = cs->frequency;
    buf->startTime = cs->startTime;
    buf->stopTime = cs->stopTime;
    buf->managerID = cs->managerRef.index;
    buf->accumRootNameID = cs->accumRootName.GetIndex();
    buf->animNotesID = cs->animNotesRef.IsEmpty() ? NIF_NPOS : cs->animNotesRef.index;
    buf->animNotesCount = cs->animNotesRefs.GetSize();

    return 0;
}


/* Add a ControllerSequence block */
int addControllerSequence(void* nifref, const char* name, void* inbuf, uint32_t parentID) 
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiControllerSequenceBuf* buf = static_cast<NiControllerSequenceBuf*>(inbuf);

    auto cs = std::make_unique<NiControllerSequence>();
    uint32_t newid = hdr->AddBlock(std::move(cs));
    NiControllerSequence* csblock = hdr->GetBlock<NiControllerSequence>(newid);
    csblock->name.get() = name;
    if (assignControllerSequence(nifref, newid, buf)) return NIF_NPOS;

    uint32_t p = buf->managerID;
    if (parentID != NIF_NPOS) p = parentID;

    if (p != NIF_NPOS) {
        NiControllerManager* mgr = hdr->GetBlock<NiControllerManager>(p);
        mgr->controllerSequenceRefs.AddBlockRef(newid);
    }

    return newid;
}


/* Return the "ControllerLink" blocks, children of NiControllerSequence blocks. 

    buflen = number of allocated buffers in buf. May be 0.

    buf = Pointer to an ARRAY of ControllerLinkBuf blocks. Caller must allocate as many as there 
    are blocks.

    Returns number of controlled blocks actually owned by the ControlelerSequence.
*/
int getControlledBlocks(void* nifref, uint32_t csID, int buflen, void* buf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiControllerSequence* cs = hdr->GetBlock<NiControllerSequence>(csID);
    ControllerLinkBuf* blocks = static_cast<ControllerLinkBuf*>(buf);

    CheckID(cs);
    CheckBuf(blocks, BUFFER_TYPES::NiControllerLinkBufType, ControllerLinkBuf);

    //if (blocks[0].bufSize < sizeof(ControllerLinkBuf) * cs->controlledBlocks.size()) {
    //    niflydll::LogWrite("ERROR: ControllerLinkBuf buffer wrong size.");
    //    return 2;
    //}

    int i = 0;
    for (auto& cl : cs->controlledBlocks) {
        if (i >= buflen) break;

        ControllerLinkBuf* b = &blocks[i];
        b->interpolatorID = cl.interpolatorRef.index;
        b->controllerID = cl.controllerRef.index;
        b->priority = cl.priority;
        b->nodeName = cl.nodeName.GetIndex();
        b->propType = cl.propType.GetIndex();
        b->ctrlType = cl.ctrlType.GetIndex();
        b->ctrlID = cl.ctrlID.GetIndex();
        b->interpID = cl.interpID.GetIndex();
        i++;
    }

    return cs->controlledBlocks.size();
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int addControlledBlock(void* nifref, const char* name, void* buffer, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    ControllerLinkBuf* b = static_cast<ControllerLinkBuf*>(buffer);
    NiControllerSequence* cs = hdr->GetBlock<NiControllerSequence>(parent);

    ControllerLink cl;
    cl.interpolatorRef.index = b->interpolatorID;
    cl.controllerRef.index = b->controllerID;
    cl.priority = b->priority;
    cl.nodeName.SetIndex(b->nodeName);
    cl.nodeName.get() = hdr->GetStringById(b->nodeName);
    cl.propType.SetIndex(b->propType);
    cl.propType.get() = hdr->GetStringById(b->propType);
    cl.ctrlType.SetIndex(b->ctrlType);
    cl.ctrlType.get() = hdr->GetStringById(b->ctrlType);
    cl.ctrlID.SetIndex(b->ctrlID);
    cl.ctrlID.get() = hdr->GetStringById(b->ctrlID);
    cl.interpID.SetIndex(b->interpID);
    cl.interpID.get() = hdr->GetStringById(b->interpID);

    cs->controlledBlocks.push_back(cl);

    NiMultiTargetTransformController* mttc
        = hdr->GetBlock<NiMultiTargetTransformController>(b->controllerID);
    if (mttc) {
        int targID = findBlockByName(nifref, cl.nodeName.get().c_str());
        if (find(mttc->targetRefs.cbegin(), mttc->targetRefs.cend(), targID) == mttc->targetRefs.cend())
            mttc->targetRefs.AddBlockRef(targID);
    }

    return cs->controlledBlocks.size();
}

int getTransformInterpolator(void* nifref, uint32_t tiID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiTransformInterpolator* ti = hdr->GetBlock<NiTransformInterpolator>(tiID);
    NiTransformInterpolatorBuf* buf = static_cast<NiTransformInterpolatorBuf*>(inbuf);

    CheckID(ti);

    CheckBuf(buf, BUFFER_TYPES::NiTransformInterpolatorBufType, NiTransformInterpolatorBuf);

    for (int i=0; i < 3; i++) buf->translation[i] = ti->translation[i];
    buf->rotation[0] = ti->rotation.w;
    buf->rotation[1] = ti->rotation.x;
    buf->rotation[2] = ti->rotation.y;
    buf->rotation[3] = ti->rotation.z;
    buf->scale = ti->scale;
    buf->dataID = ti->dataRef.index;

    return 0;
}

int applyTransformInterpolator(NiTransformInterpolator* ti, NiTransformInterpolatorBuf* buf) {
    for (int i = 0; i < 3; i++) 
        ti->translation[i] = buf->translation[i];
    ti->rotation.w = buf->rotation[0];
    ti->rotation.x = buf->rotation[1];
    ti->rotation.y = buf->rotation[2];
    ti->rotation.z = buf->rotation[3];
    ti->scale = buf->scale;
    ti->dataRef.index = buf->dataID;
    return 0;
}

int setTransformInterpolator(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiTransformInterpolatorBuf* buf = static_cast<NiTransformInterpolatorBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::NiTransformInterpolatorBufType, NiTransformInterpolatorBuf);
    
    NiTransformInterpolator* ti = hdr->GetBlock<NiTransformInterpolator>(id);

    if (!ti) {
        niflydll::LogWriteEf("NiTransformInterpolator node %d not found", id);
        return -1;
    }
    
    return applyTransformInterpolator(ti, buf);
}

int addTransformInterpolator(void* nifref, const char* name, void* inbuf, uint32_t parentID) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiTransformInterpolatorBuf* buf = static_cast<NiTransformInterpolatorBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::NiTransformInterpolatorBufType, NiTransformInterpolatorBuf);

    auto tiNew = std::make_unique<NiTransformInterpolator>();
    uint32_t id = hdr->AddBlock(std::move(tiNew));
    NiTransformInterpolator* ti = hdr->GetBlock<NiTransformInterpolator>(id);

    if (applyTransformInterpolator(ti, buf) == 0)
        return id;
    else
        return NIF_NPOS;
}

int getNiPoint3Interpolator(void* nifref, uint32_t tiID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiPoint3Interpolator* ti = hdr->GetBlock<NiPoint3Interpolator>(tiID);
    NiPoint3InterpolatorBuf* buf = static_cast<NiPoint3InterpolatorBuf*>(inbuf);

    CheckID(ti);
    CheckBuf(buf, BUFFER_TYPES::NiPoint3InterpolatorBufType, NiPoint3InterpolatorBuf);

    for (int i = 0; i < 3; i++) buf->value[i] = ti->point3Value[i];
    buf->dataID = ti->dataRef.index;

    return 0;
}

int addNiPoint3Interpolator(void* nifref, const char* name, void* inbuf, uint32_t parentID) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiPoint3InterpolatorBuf* buf = static_cast<NiPoint3InterpolatorBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::NiPoint3InterpolatorBufType, NiPoint3InterpolatorBuf);

    auto ti = std::make_unique<NiPoint3Interpolator>();
    for (int i = 0; i < 3; i++) ti->point3Value[i] = buf->value[i];
    ti->dataRef.index = buf->dataID;

    return hdr->AddBlock(std::move(ti));
}

int getNiFloatInterpolator(void* nifref, uint32_t tiID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiFloatInterpolator* ti = hdr->GetBlock<NiFloatInterpolator>(tiID);
    NiFloatInterpolatorBuf* buf = static_cast<NiFloatInterpolatorBuf*>(inbuf);

    CheckID(ti);
    CheckBuf(buf, BUFFER_TYPES::NiFloatInterpolatorBufType, NiFloatInterpolatorBuf);

    buf->value = ti->floatValue;
    buf->dataID = ti->dataRef.index;

    return 0;
}

int addNiFloatInterpolator(void* nifref, const char* name, void* inbuf, uint32_t parentID) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiFloatInterpolatorBuf* buf = static_cast<NiFloatInterpolatorBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::NiFloatInterpolatorBufType, NiFloatInterpolatorBuf);

    auto ti = std::make_unique<NiFloatInterpolator>();

    ti->floatValue = buf->value;
    ti->dataRef.index = buf->dataID;

    return hdr->AddBlock(std::move(ti));
}

int getNiBoolInterpolator(void* nifref, uint32_t tiID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiBoolInterpolator* ti = hdr->GetBlock<NiBoolInterpolator>(tiID);
    NiBoolInterpolatorBuf* buf = static_cast<NiBoolInterpolatorBuf*>(inbuf);

    CheckID(ti);
    CheckBuf(buf, BUFFER_TYPES::NiBoolInterpolatorBufType, NiBoolInterpolatorBuf);

    buf->boolValue = ti->boolValue;
    buf->dataID = ti->dataRef.index;

    return 0;
}

int addNiBoolInterpolator(void* nifref, const char* name, void* inbuf, uint32_t parentID) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiBoolInterpolatorBuf* buf = static_cast<NiBoolInterpolatorBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::NiBoolInterpolatorBufType, NiBoolInterpolatorBuf);

    auto ti = std::make_unique<NiBoolInterpolator>();

    ti->boolValue = buf->boolValue;
    ti->dataRef.index = buf->dataID;

    return hdr->AddBlock(std::move(ti));
}

int getNiBlendInterpolator(void* nifref, uint32_t tiID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiBlendInterpolatorBuf* buf = static_cast<NiBlendInterpolatorBuf*>(inbuf);

    NiBlendInterpolator* interp = nullptr;
    nifly::NiBlendBoolInterpolator* bi = hdr->GetBlock<nifly::NiBlendBoolInterpolator>(tiID);
    nifly::NiBlendFloatInterpolator* fi = hdr->GetBlock<nifly::NiBlendFloatInterpolator>(tiID);
    nifly::NiBlendPoint3Interpolator* p3i = hdr->GetBlock<nifly::NiBlendPoint3Interpolator>(tiID);
    nifly::NiBlendTransformInterpolator* xfi = hdr->GetBlock<nifly::NiBlendTransformInterpolator>(tiID);
    
    if (bi) {
        interp = bi;
        buf->boolValue = bi->value;
    }
    else if (fi) {
        interp = fi;
        buf->floatValue = fi->value;
    }
    else if (p3i) {
        interp = p3i;
        buf->point3Value = p3i->point;
    }
    else if (xfi) {
        interp = xfi;
    }
    CheckID(interp);
    CheckBuf5(buf, 
        BUFFER_TYPES::NiBlendInterpolatorBufType, 
        BUFFER_TYPES::NiBlendBoolInterpolatorBufType, 
        BUFFER_TYPES::NiBlendFloatInterpolatorBufType, 
        BUFFER_TYPES::NiBlendPoint3InterpolatorBufType, 
        BUFFER_TYPES::NiBlendTransformInterpolatorBufType,
        NiBlendInterpolatorBuf);

    buf->arraySize = (uint8_t) interp->arraySize;
    buf->flags = interp->flags;
    buf->weightThreshold = interp->weightThreshold;
    buf->interpCount = (uint8_t) interp->interpCount;
    buf->singleIndex = interp->singleIndex;
    buf->highPriority = interp->highPriority;
    buf->nextHighPriority = interp->nextHighPriority;
    buf->singleTime = interp->singleTime;
    buf->highWeightsSum = interp->highWeightsSum;
    buf->highEaseSpinner = interp->highEaseSpinner;

    return 0;
}

int addNiBlendInterpolator(void* nifref, const char* name, void* inbuf, uint32_t parentID) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiBlendInterpolatorBuf* buf = static_cast<NiBlendInterpolatorBuf*>(inbuf);

    CheckBuf4(buf, 
        BUFFER_TYPES::NiBlendBoolInterpolatorBufType, 
        BUFFER_TYPES::NiBlendFloatInterpolatorBufType, 
        BUFFER_TYPES::NiBlendPoint3InterpolatorBufType, 
        BUFFER_TYPES::NiBlendTransformInterpolatorBufType, 
        NiBlendInterpolatorBuf);

    if (buf->bufType == NiBlendBoolInterpolatorBufType) {
        auto intp = std::make_unique<NiBlendBoolInterpolator>();
        return hdr->AddBlock(std::move(intp));
    }

    if (buf->bufType == NiBlendFloatInterpolatorBufType) {
        auto intp = std::make_unique<NiBlendFloatInterpolator>();
        return hdr->AddBlock(std::move(intp));
    }

    if (buf->bufType == NiBlendPoint3InterpolatorBufType) {
        auto intp = std::make_unique<NiBlendPoint3Interpolator>();
        return hdr->AddBlock(std::move(intp));
    }

    if (buf->bufType == NiBlendTransformInterpolatorBufType) {
        auto intp = std::make_unique<NiBlendTransformInterpolator>();
        return hdr->AddBlock(std::move(intp));
    }

    return NIF_NPOS;
}

void getTimeController(NifFile* nif, NiTimeController* tc, void* inbuf) {
    NiHeader hdr = nif->GetHeader();
    NiTimeControllerBuf* buf = static_cast<NiTimeControllerBuf*>(inbuf);
    buf->nextControllerID = tc->nextControllerRef.index;
    buf->flags = tc->flags;
    buf->frequency = tc->frequency;
    buf->phase = tc->phase;
    buf->startTime = tc->startTime;
    buf->stopTime = tc->stopTime;
    buf->targetID = tc->targetRef.index;
}

void setTimeController(NifFile* nif, NiTimeController* tc, void* inbuf) {
    NiTimeControllerBuf* buf = static_cast<NiTimeControllerBuf*>(inbuf);

    tc->nextControllerRef.index = buf->nextControllerID;
    tc->flags = buf->flags;
    tc->frequency = buf->frequency;
    tc->phase = buf->phase;
    tc->startTime = buf->startTime;
    tc->stopTime = buf->stopTime;
    tc->targetRef.index = buf->targetID;
}

int getMultiTargetTransformController(void* nifref, uint32_t mttcID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiMultiTargetTransformControllerBuf* buf = static_cast<NiMultiTargetTransformControllerBuf*>(inbuf);
    NiMultiTargetTransformController* mttc 
        = hdr.GetBlock<NiMultiTargetTransformController>(uint32_t(mttcID));

    CheckID(mttc);
    CheckBuf(buf, BUFFER_TYPES::NiMultiTargetTransformControllerBufType, NiMultiTargetTransformControllerBuf);

	buf->id = mttcID;
    getTimeController(nif, mttc, inbuf);
    buf->targetCount = mttc->targetRefs.GetSize();

    return 0;
}


NIFLY_API int getExtraTargets(
    void* nifref, uint32_t mttcID, int buflen, uint32_t* targetIDs) 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    NiMultiTargetTransformController* mttc 
        = hdr.GetBlock<NiMultiTargetTransformController>(uint32_t(mttcID));
    int i = 0;
    for (auto& t : mttc->targetRefs) {
        if (i >= buflen) break;
        targetIDs[i++] = t.index;
    }
    return mttc->targetRefs.GetSize();
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


int addMultiTargetTransformController(void* nifref, const char* name, void* inbuf, uint32_t parentID) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiMultiTargetTransformControllerBuf* buf = static_cast<NiMultiTargetTransformControllerBuf*>(inbuf);

    CheckBuf(buf, BUFFER_TYPES::NiMultiTargetTransformControllerBufType, NiMultiTargetTransformControllerBuf);

    auto mttc = std::make_unique<NiMultiTargetTransformController>();
    setTimeController(nif, mttc.get(), inbuf);

    return hdr->AddBlock(std::move(mttc));
}

int getTransformData(void* nifref, uint32_t nodeIndex, void* inbuf)
/*
    Return a Transform Data block.
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTransformData* sh = hdr->GetBlock<NiTransformData>(nodeIndex);
    NiTransformDataBuf* buf = static_cast<NiTransformDataBuf*>(inbuf);

    CheckID(sh);

    CheckBuf(buf, BUFFER_TYPES::NiTransformDataBufType, NiTransformDataBuf);

    buf->rotationType = sh->rotationType;
    buf->quaternionKeyCount = uint32_t(sh->quaternionKeys.size());
    buf->xRotations.interpolation = sh->xRotations.GetInterpolationType();
    buf->xRotations.numKeys = sh->xRotations.GetNumKeys();
    buf->yRotations.interpolation = sh->yRotations.GetInterpolationType();
    buf->yRotations.numKeys = sh->yRotations.GetNumKeys();
    buf->zRotations.interpolation = sh->zRotations.GetInterpolationType();
    buf->zRotations.numKeys = sh->zRotations.GetNumKeys();
    buf->translations.interpolation = sh->translations.GetInterpolationType();
    buf->translations.numKeys = sh->translations.GetNumKeys();
    buf->scales.interpolation = sh->scales.GetInterpolationType();
    buf->scales.numKeys = sh->scales.GetNumKeys();

    return 0;
};

int addTransformData(void* nifref, const char* name, void* b, uint32_t parent)
/*
    Add a Transform Data block. If supplied, parent is the NiTransformInterpolator that 
    uses this data.
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiTransformDataBuf* buf = static_cast<NiTransformDataBuf*>(b);
    
    CheckBuf(buf, BUFFER_TYPES::NiTransformDataBufType, NiTransformDataBuf);

    auto sh = std::make_unique<NiTransformData>();

    sh->rotationType = NiKeyType(buf->rotationType);
    sh->xRotations.SetInterpolationType(NiKeyType(buf->xRotations.interpolation));
    sh->yRotations.SetInterpolationType(NiKeyType(buf->yRotations.interpolation));
    sh->zRotations.SetInterpolationType(NiKeyType(buf->zRotations.interpolation));
    sh->translations.SetInterpolationType(NiKeyType(buf->translations.interpolation));
    sh->scales.SetInterpolationType(NiKeyType(buf->scales.interpolation));

    int td = hdr->AddBlock(std::move(sh));
    if (parent != NIF_NPOS) {
        NiTransformInterpolator* ti = hdr->GetBlock<NiTransformInterpolator>(parent);
        ti->dataRef.index = td;
    }

    return td;
};

int getNiPosData(void* nifref, uint32_t nodeIndex, void* inbuf)
/*
    Return a NiPosData block.
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiPosData* sh = hdr->GetBlock<NiPosData>(nodeIndex);
    NiPosDataBuf* buf = static_cast<NiPosDataBuf*>(inbuf);

    CheckID(sh);
    CheckBuf(buf, BUFFER_TYPES::NiPosDataBufType, NiPosDataBuf);

    buf->keys.numKeys = sh->data.GetNumKeys();
    buf->keys.interpolation = sh->data.GetInterpolationType();

    return 0;
};

int addNiPosData(void* nifref, const char* name, void* b, uint32_t parent)
/*
    Add a NiPosData block. If supplied, parent is the NiPoint3Interpolator that
    uses this data.
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiPosDataBuf* buf = static_cast<NiPosDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiPosDataBufType, NiPosDataBuf);

    auto sh = std::make_unique<NiPosData>();

    sh->data.SetInterpolationType(NiKeyType(buf->keys.interpolation));

    int td = hdr->AddBlock(std::move(sh));
    if (parent != NIF_NPOS) {
        NiPoint3Interpolator* ti = hdr->GetBlock<NiPoint3Interpolator>(parent);
        ti->dataRef.index = td;
    }

    return td;
};

int getNiFloatData(void* nifref, uint32_t nodeIndex, void* inbuf)
/*
    Return a NiFloatData block.
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiFloatData* sh = hdr->GetBlock<NiFloatData>(nodeIndex);
    NiFloatDataBuf* buf = static_cast<NiFloatDataBuf*>(inbuf);

    CheckID(sh);
    CheckBuf(buf, BUFFER_TYPES::NiFloatDataBufType, NiFloatDataBuf);

    buf->keys.numKeys = sh->data.GetNumKeys();
    buf->keys.interpolation = sh->data.GetInterpolationType();

    return 0;
};

int addNiFloatData(void* nifref, const char* name, void* b, uint32_t parent)
/*
    Add a NiFloatData block. If supplied, parent is the NiFloatInterpolator that
    uses this data.
    */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiFloatDataBuf* buf = static_cast<NiFloatDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiFloatDataBufType, NiFloatDataBuf);

    auto sh = std::make_unique<NiFloatData>();

    sh->data.SetInterpolationType(NiKeyType(buf->keys.interpolation));

    int td = hdr->AddBlock(std::move(sh));
    if (parent != NIF_NPOS) {
        NiFloatInterpolator* ti = hdr->GetBlock<NiFloatInterpolator>(parent);
        ti->dataRef.index = td;
    }

    return td;
};

int getNiBoolData(void* nifref, uint32_t nodeIndex, void* inbuf)
/* Return a NiBoolData block: its key count and key type. */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiBoolData* bd = hdr->GetBlock<NiBoolData>(nodeIndex);
    NiBoolDataBuf* buf = static_cast<NiBoolDataBuf*>(inbuf);

    CheckID(bd);
    CheckBuf(buf, BUFFER_TYPES::NiBoolDataBufType, NiBoolDataBuf);

    buf->keys.numKeys = bd->data.GetNumKeys();
    buf->keys.interpolation = bd->data.GetInterpolationType();
    return 0;
};

int addNiBoolData(void* nifref, const char* name, void* b, uint32_t parent)
/* Add a NiBoolData block. If supplied, parent is the NiBoolInterpolator that uses it. */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiBoolDataBuf* buf = static_cast<NiBoolDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiBoolDataBufType, NiBoolDataBuf);

    auto bd = std::make_unique<NiBoolData>();
    bd->data.SetInterpolationType(NiKeyType(buf->keys.interpolation));

    int id = hdr->AddBlock(std::move(bd));
    if (parent != NIF_NPOS) {
        NiBoolInterpolator* bi = hdr->GetBlock<NiBoolInterpolator>(parent);
        if (bi) bi->dataRef.index = id;
    }
    return id;
};

void readKey(NiAnimKeyQuadXYZBuf& kb, NiAnimationKey<float> k) {
    kb.time = k.time;
    kb.value = k.value;
    kb.forward = k.forward;
    kb.backward = k.backward;
}

void setKey(NiAnimationKey<float>& k, NiAnimKeyQuadXYZBuf& kb) {
    k.time = kb.time;
    k.value = kb.value;
    k.forward = kb.forward;
    k.backward = kb.backward;
}

NIFLY_API void getAnimKeyQuadXYZ(void* nifref, int tdID, char dimension, int frame, NiAnimKeyQuadXYZBuf *buf)
/* Get the animation key for frame 'frame', for the dimension given. */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiTransformData* td = hdr.GetBlock<NiTransformData>(tdID);

    if (dimension == 'X') readKey(*buf, td->xRotations.GetKey(frame));
    else if (dimension == 'Y') readKey(*buf, td->yRotations.GetKey(frame));
    else if (dimension == 'Z') readKey(*buf, td->zRotations.GetKey(frame));
    else if (dimension == 'S') readKey(*buf, td->scales.GetKey(frame));
    NIFLY_GUARD_END_VOID
}

NIFLY_API void addAnimKeyQuadXYZ(void* nifref, int tdID, char dimension, NiAnimKeyQuadXYZBuf *buf)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTransformData* td = hdr->GetBlock<NiTransformData>(tdID);

    NiAnimationKey<float> k;
    setKey(k, *buf);
    if (dimension == 'X') td->xRotations.AddKey(k);
    else if (dimension == 'Y') td->yRotations.AddKey(k);
    else if (dimension == 'Z') td->zRotations.AddKey(k);
    else if (dimension == 'S') td->scales.AddKey(k);
    NIFLY_GUARD_END_VOID
}

NIFLY_API int getAnimKeyQuadFloat(void* nifref, int tdID, int frame, NiAnimKeyQuadXYZBuf* buf)
/* Get the animation key for frame 'frame'. */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiFloatData* td = hdr.GetBlock<NiFloatData>(tdID);

    if (!td) {
        niflydll::LogWriteEf("getAnimKeyQuadFloat called on invalid node %d", tdID); 
        return -1;
    }

    if (uint32_t(frame) >= td->data.GetNumKeys()) {
        niflydll::LogWriteEf("getAnimKeyQuadFloat called on invalid frame %d", frame);
        return -1;
    }

    buf->time = td->data.GetKey(frame).time;
    buf->value = td->data.GetKey(frame).value;
    buf->forward = td->data.GetKey(frame).forward;
    buf->backward = td->data.GetKey(frame).backward;

    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void addAnimKeyQuadFloat(void* nifref, int dataBlockID, NiAnimKeyQuadXYZBuf* buf)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiFloatData* dataBlock = hdr->GetBlock<NiFloatData>(dataBlockID);

    NiAnimationKey<float> k;
    setKey(k, *buf);
    dataBlock->data.AddKey(k);
    NIFLY_GUARD_END_VOID
}

NIFLY_API void getAnimKeyLinearXYZ(void* nifref, int tdID, char dimension, int frame, NiAnimKeyLinearBuf *buf)
/* Return linear data (time, value). Dimension X, Y, or Z reads that channel of the transform
   data's rotations; S reads its scales. */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiTransformData* td = hdr.GetBlock<NiTransformData>(tdID);

    NiAnimationKey<float> k;
    if (dimension == 'X') k = td->xRotations.GetKey(frame);
    if (dimension == 'Y') k = td->yRotations.GetKey(frame);
    if (dimension == 'Z') k = td->zRotations.GetKey(frame);
    if (dimension == 'S') k = td->scales.GetKey(frame);

    buf->time = k.time; 
    buf->value = k.value;
    NIFLY_GUARD_END_VOID
}

NIFLY_API void addAnimKeyLinearXYZ(void* nifref, int tdID, char dimension, NiAnimKeyLinearBuf *buf)
/* Add a linear key (time, value) to one dimension of a transform data block's rotations.
   Linear keys carry no tangents, which is the only difference from addAnimKeyQuadXYZ. */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTransformData* td = hdr->GetBlock<NiTransformData>(tdID);

    if (!td) {
        niflydll::LogWriteEf("addAnimKeyLinearXYZ called on invalid node %d", tdID);
        return;
    }

    NiAnimationKey<float> k;
    k.time = buf->time;
    k.value = buf->value;

    if (dimension == 'X') td->xRotations.AddKey(k);
    else if (dimension == 'Y') td->yRotations.AddKey(k);
    else if (dimension == 'Z') td->zRotations.AddKey(k);
    else if (dimension == 'S') td->scales.AddKey(k);
    NIFLY_GUARD_END_VOID
}

NIFLY_API int getAnimKeyLinear(void* nifref, int blockID, int frame, NiAnimKeyLinearBuf *buf)
/* Return linear data (time, value) from an NiFloatData block, or from a NiBoolData block
   (its byte value as a float). */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    if (auto* bd = hdr->GetBlock<NiBoolData>(blockID)) {
        if (frame < 0 || uint32_t(frame) >= bd->data.GetNumKeys()) {
            niflydll::LogWriteEf("getAnimKeyLinear called on invalid frame %d", frame);
            return -1;
        }
        NiAnimationKey<uint8_t> k = bd->data.GetKey(frame);
        buf->time = k.time;
        buf->value = float(k.value);
        return 0;
    }
    nifly::NiFloatData* fd = hdr->GetBlock<NiFloatData>(blockID);

    if (!fd) {
        niflydll::LogWriteEf("getAnimKeyLinear called on invalid node %d", blockID);
        return -1;
    }

    if (uint32_t(frame) >= fd->data.GetNumKeys()) {
        niflydll::LogWriteEf("getAnimKeyQuadFloat called on invalid frame %d", frame);
        return -1;
    }

    NiAnimationKey<float> k;
    k = fd->data.GetKey(frame);

    buf->time = k.time; 
    buf->value = k.value;

    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API void addAnimKeyLinear(void* nifref, int blockID, NiAnimKeyLinearBuf* buf)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    if (auto* bd = hdr->GetBlock<NiBoolData>(blockID)) {
        NiAnimationKey<uint8_t> bk;
        bk.time = buf->time;
        bk.value = uint8_t(buf->value + 0.5f);
        bd->data.AddKey(bk);
        return;
    }
    nifly::NiFloatData* fd = hdr->GetBlock<NiFloatData>(blockID);
    if (!fd) {
        niflydll::LogWriteEf("addAnimKeyLinear called on invalid block %d", blockID);
        return;
    }

    NiAnimationKey<float> k;

    k.time = buf->time;
    k.value = buf->value;

    fd->data.AddKey(k);
    NIFLY_GUARD_END_VOID
}

NIFLY_API void getAnimKeyLinearQuat(void* nifref, int tdID, int frame, NiAnimKeyLinearQuatBuf* buf)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTransformData* td = hdr->GetBlock<NiTransformData>(tdID);

    NiAnimationKey<Quaternion> k = td->quaternionKeys[frame];

    buf->time = k.time;
    buf->value[0] = k.value.w;
    buf->value[1] = k.value.x;
    buf->value[2] = k.value.y;
    buf->value[3] = k.value.z;
    NIFLY_GUARD_END_VOID
}

NIFLY_API void addAnimKeyLinearQuat(void* nifref, int tdID, NiAnimKeyLinearQuatBuf* buf)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTransformData* td = hdr->GetBlock<NiTransformData>(tdID);

    NiAnimationKey<Quaternion> k;

    k.time = buf->time;
    k.value.w = buf->value[0];
    k.value.x = buf->value[1];
    k.value.y = buf->value[2];
    k.value.z = buf->value[3];

    td->quaternionKeys.push_back(k);
    NIFLY_GUARD_END_VOID
}

NIFLY_API void getAnimKeyLinearTrans(void* nifref, int tdID, int frame, NiAnimKeyLinearTransBuf *buf)
/* Return the linear animation key at frame "frame". */ {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiTransformData* td = hdr.GetBlock<NiTransformData>(tdID);
    
    auto k = td->translations.GetKey(frame);
    buf->time = k.time;
    buf->value[0] = k.value[0];
    buf->value[1] = k.value[1];
    buf->value[2] = k.value[2];
    NIFLY_GUARD_END_VOID
}

NIFLY_API void addAnimKeyLinearTrans(void* nifref, int tdID, NiAnimKeyLinearTransBuf *buf)
/* Add a linear animation key. Key frames must be added in order. 
    tdID = ID of parent NiTransformationData node. 
    */ 
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTransformData* td = hdr->GetBlock<NiTransformData>(tdID);
    
    nifly::NiAnimationKey<Vector3> k;
    k.time = buf->time;
    k.value[0] = buf->value[0];
    k.value[1] = buf->value[1];
    k.value[2] = buf->value[2];
    td->translations.AddKey(k);
    NIFLY_GUARD_END_VOID
}


NIFLY_API void getAnimKeyQuadTrans(void* nifref, int tdID, int frame, NiAnimKeyQuadTransBuf *buf)
/* Return the quad animation key at frame "frame". */ {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiTransformData* td = hdr.GetBlock<NiTransformData>(tdID);
    if (td) {
        auto k = td->translations.GetKey(frame);
        buf->time = k.time;
        for (int i = 0; i < 3; i++) buf->value[i] = k.value[i];
        for (int i = 0; i < 3; i++) buf->forward[i] = k.forward[i];
        for (int i = 0; i < 3; i++) buf->backward[i] = k.backward[i];
        return;
    };
    
    nifly::NiPosData* pd = hdr.GetBlock<NiPosData>(tdID);
    if (pd) {
        auto k = pd->data.GetKey(frame);
        buf->time = k.time;
        for (int i = 0; i < 3; i++) buf->value[i] = k.value[i];
        for (int i = 0; i < 3; i++) buf->forward[i] = k.forward[i];
        for (int i = 0; i < 3; i++) buf->backward[i] = k.backward[i];
        return;
    }
    NIFLY_GUARD_END_VOID
}


NIFLY_API void addAnimKeyQuadTrans(void* nifref, int tdID, NiAnimKeyQuadTransBuf *buf)
/* Add a quad animation key. */ {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiAnimationKey<Vector3> k;
    k.time = buf->time;
    k.value[0] = buf->value[0];
    k.value[1] = buf->value[1];
    k.value[2] = buf->value[2];
    k.backward[0] = buf->backward[0];
    k.backward[1] = buf->backward[1];
    k.backward[2] = buf->backward[2];
    k.forward[0] = buf->forward[0];
    k.forward[1] = buf->forward[1];
    k.forward[2] = buf->forward[2];


    nifly::NiTransformData* td = hdr.GetBlock<NiTransformData>(tdID);
    if (td) {
        td->translations.AddKey(k);
        return;
    };
    
    nifly::NiPosData* pd = hdr.GetBlock<NiPosData>(tdID);
    if (pd) {
        pd->data.AddKey(k);
        return;
    }
    NIFLY_GUARD_END_VOID
}


NIFLY_API int getTransformDataValues(void* nifref, int nodeIndex, 
    NiAnimationKeyQuatBuf* qBuf, 
    NiAnimationKeyFloatBuf* xRotBuf, 
    NiAnimationKeyFloatBuf* yRotBuf, 
    NiAnimationKeyFloatBuf* zRotBuf,
    NiAnimationKeyVec3Buf* transBuf,
    NiAnimationKeyFloatBuf* scaleBuf
    )
/*
    Return the arrays of values associated with a Transform Data block. Buffer sizes must have been 
    allocated correctly by the caller according to values returned by getTransformData.
    */
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader hdr = nif->GetHeader();
    nifly::NiTransformData* sh = hdr.GetBlock<NiTransformData>(nodeIndex);

    if (sh) {
        for (auto& q : sh->quaternionKeys) {
            assignQ(qBuf->backward, q.backward);
            assignQ(qBuf->forward, q.forward);
            qBuf->tbcBias = q.tbc.bias;
            qBuf->tbcContinuity = q.tbc.continuity;
            qBuf->tbcTension = q.tbc.tension;
            qBuf->time = q.time;
            qBuf->type = q.type;
            assignQ(qBuf->value, q.value);
            qBuf++;
        };

        for (uint32_t i = 0; i < sh->xRotations.GetNumKeys(); i++) {
            NiAnimationKey<float> k = sh->xRotations.GetKey(i);
            xRotBuf->backward = k.backward;
            xRotBuf->forward = k.forward;
            xRotBuf->tbcBias = k.tbc.bias;
            xRotBuf->tbcContinuity = k.tbc.continuity;
            xRotBuf->tbcTension = k.tbc.tension;
            xRotBuf->time = k.time;
            xRotBuf->type = k.type;
            xRotBuf->value = k.value;
            xRotBuf++;
        };

        for (uint32_t i = 0; i < sh->yRotations.GetNumKeys(); i++) {
            NiAnimationKey<float> k = sh->yRotations.GetKey(i);
            yRotBuf->backward = k.backward;
            yRotBuf->forward = k.forward;
            yRotBuf->tbcBias = k.tbc.bias;
            yRotBuf->tbcContinuity = k.tbc.continuity;
            yRotBuf->tbcTension = k.tbc.tension;
            yRotBuf->time = k.time;
            yRotBuf->type = k.type;
            yRotBuf->value = k.value;
            yRotBuf++;
        };

        for (uint32_t i = 0; i < sh->zRotations.GetNumKeys(); i++) {
            NiAnimationKey<float> k = sh->zRotations.GetKey(i);
            zRotBuf->backward = k.backward;
            zRotBuf->forward = k.forward;
            zRotBuf->tbcBias = k.tbc.bias;
            zRotBuf->tbcContinuity = k.tbc.continuity;
            zRotBuf->tbcTension = k.tbc.tension;
            zRotBuf->time = k.time;
            zRotBuf->type = k.type;
            zRotBuf->value = k.value;
            zRotBuf++;
        };

        for (uint32_t i = 0; i < sh->translations.GetNumKeys(); i++) {
            NiAnimationKey<Vector3> k = sh->translations.GetKey(i);
            assignVec3(transBuf->backward, k.backward);
            assignVec3(transBuf->forward, k.forward);
            transBuf->tbcBias = k.tbc.bias;
            transBuf->tbcContinuity = k.tbc.continuity;
            transBuf->tbcTension = k.tbc.tension;
            transBuf->time = k.time;
            transBuf->type = k.type;
            assignVec3(transBuf->value, k.value);
            transBuf++;
        };

        for (uint32_t i = 0; i < sh->scales.GetNumKeys(); i++) {
            NiAnimationKey<float> k = sh->scales.GetKey(i);
            scaleBuf->backward = k.backward;
            scaleBuf->forward = k.forward;
            scaleBuf->tbcBias = k.tbc.bias;
            scaleBuf->tbcContinuity = k.tbc.continuity;
            scaleBuf->tbcTension = k.tbc.tension;
            scaleBuf->time = k.time;
            scaleBuf->type = k.type;
            scaleBuf->value = k.value;
            scaleBuf++;
        };

        return 1;
    }
    else
        return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};

int getNiSingleInterpController(void* nifref, uint32_t nodeIndex, void* inbuf)
/* Handles all NiSingleInterpController subclasses */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiSingleInterpControllerBuf* buf = static_cast<NiSingleInterpControllerBuf*>(inbuf);
    NiSingleInterpController* ctl = hdr->GetBlock<NiSingleInterpController>(nodeIndex);

    CheckBuf9(buf, 
        BUFFER_TYPES::NiSingleInterpControllerBufType, 
        BUFFER_TYPES::BSEffectShaderPropertyColorControllerBufType,
        BUFFER_TYPES::BSEffectShaderPropertyFloatControllerBufType,
        BUFFER_TYPES::BSLightingShaderPropertyColorControllerBufType,
        BUFFER_TYPES::BSLightingShaderPropertyFloatControllerBufType,
        BUFFER_TYPES::BSNiAlphaPropertyTestRefControllerBufType,
        BUFFER_TYPES::NiTransformControllerBufType,
        BUFFER_TYPES::NiBoolInterpControllerBufType,
        BUFFER_TYPES::NiVisControllerBufType,
        NiSingleInterpControllerBuf);

    buf->flags = ctl->flags;
    buf->frequency = ctl->frequency;
    buf->phase = ctl->phase;
    buf->startTime = ctl->startTime;
    buf->stopTime = ctl->stopTime;
    buf->targetID = ctl->targetRef.index;
    buf->interpolatorID = ctl->interpolatorRef.index;

    NiTransformController* tc
        = hdr->GetBlock<NiTransformController>(nodeIndex);
    if (tc) {
        buf->bufType = NiTransformControllerBufType;
        return 0;
    }
    
    BSEffectShaderPropertyColorController* ecc 
        = hdr->GetBlock<BSEffectShaderPropertyColorController>(nodeIndex);
    if (ecc) {
        buf->bufType = BSEffectShaderPropertyColorControllerBufType;
        buf->controlledVariable = ecc->typeOfControlledColor;
        return 0;
    }
    
    BSEffectShaderPropertyFloatController* efc 
        = hdr->GetBlock<BSEffectShaderPropertyFloatController>(nodeIndex);
    if (efc) {
        buf->bufType = BSEffectShaderPropertyFloatControllerBufType;
        buf->controlledVariable = efc->typeOfControlledVariable;
        return 0;
    }

    BSLightingShaderPropertyColorController* lcc 
        = hdr->GetBlock<BSLightingShaderPropertyColorController>(nodeIndex);
    if (lcc) {
        buf->bufType = BSLightingShaderPropertyColorControllerBufType;
        buf->controlledVariable = lcc->typeOfControlledColor;
        return 0;
    }
    BSLightingShaderPropertyFloatController* lfc 
        = hdr->GetBlock<BSLightingShaderPropertyFloatController>(nodeIndex);
    if (lfc) {
        buf->bufType = BSLightingShaderPropertyFloatControllerBufType;
        buf->controlledVariable = lfc->typeOfControlledVariable;
        return 0;
    }
    BSNiAlphaPropertyTestRefController* aptr
        = hdr->GetBlock<BSNiAlphaPropertyTestRefController>(nodeIndex);
    if (aptr) {
        buf->bufType = BSNiAlphaPropertyTestRefControllerBufType;
        return 0;
    }
    return 0;
};

int addNiSingleInterpController(void* nifref, const char* name, void* b, uint32_t parent)
/* Create a NiSingleInterpController block. Actual type is block type. */
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiSingleInterpControllerBuf* buf = static_cast<NiSingleInterpControllerBuf*>(b);

    CheckBuf8(buf, 
        BUFFER_TYPES::BSEffectShaderPropertyColorControllerBufType, 
        BUFFER_TYPES::BSEffectShaderPropertyFloatControllerBufType, 
        BUFFER_TYPES::BSLightingShaderPropertyColorControllerBufType, 
        BUFFER_TYPES::BSLightingShaderPropertyFloatControllerBufType,
        BUFFER_TYPES::BSNiAlphaPropertyTestRefControllerBufType,
        BUFFER_TYPES::NiTransformControllerBufType,
        BUFFER_TYPES::NiBoolInterpControllerBufType,
		BUFFER_TYPES::NiVisControllerBufType,
        NiSingleInterpControllerBuf);

    int newid;
    NiSingleInterpController* sip = nullptr;
    if (buf->bufType == BUFFER_TYPES::BSEffectShaderPropertyColorControllerBufType) {
        auto ecc = std::make_unique<BSEffectShaderPropertyColorController>();
        ecc->typeOfControlledColor = buf->controlledVariable;
        newid = hdr->AddBlock(std::move(ecc));
        sip = hdr->GetBlock<NiSingleInterpController>(newid);
    }
    else if (buf->bufType == BUFFER_TYPES::BSEffectShaderPropertyFloatControllerBufType) {
        auto efc = std::make_unique<BSEffectShaderPropertyFloatController>();
        efc->typeOfControlledVariable = buf->controlledVariable;
        newid = hdr->AddBlock(std::move(efc));
        sip = hdr->GetBlock<NiSingleInterpController>(newid);
    } 
    else if (buf->bufType == BUFFER_TYPES::BSLightingShaderPropertyFloatControllerBufType) {
        auto lfc = std::make_unique<BSLightingShaderPropertyFloatController>();
        lfc->typeOfControlledVariable = buf->controlledVariable;
        newid = hdr->AddBlock(std::move(lfc));
        sip = hdr->GetBlock<NiSingleInterpController>(newid);
    } 
    else if (buf->bufType == BUFFER_TYPES::BSLightingShaderPropertyColorControllerBufType) {
        auto lfc = std::make_unique<BSLightingShaderPropertyColorController>();
        lfc->typeOfControlledColor = buf->controlledVariable;
        newid = hdr->AddBlock(std::move(lfc));
        sip = hdr->GetBlock<NiSingleInterpController>(newid);
    } 
    else if (buf->bufType == BUFFER_TYPES::BSNiAlphaPropertyTestRefControllerBufType) {
        auto lfc = std::make_unique<BSNiAlphaPropertyTestRefController>();
        newid = hdr->AddBlock(std::move(lfc));
        sip = hdr->GetBlock<NiSingleInterpController>(newid);
    } 
    else if (buf->bufType == BUFFER_TYPES::NiTransformControllerBufType) {
        auto efc = std::make_unique<NiTransformController>();
        newid = hdr->AddBlock(std::move(efc));
        sip = hdr->GetBlock<NiSingleInterpController>(newid);
    } 
    else if (buf->bufType == BUFFER_TYPES::NiVisControllerBufType) {
        auto vc = std::make_unique<NiVisController>();
        newid = hdr->AddBlock(std::move(vc));
        sip = hdr->GetBlock<NiSingleInterpController>(newid);
    } 
    if (!sip) {
        niflydll::LogWriteEf("NYI unimplemented block type: %d", buf->bufType);
        return NIF_NPOS;
    }

    sip->flags = buf->flags;
    sip->frequency = buf->frequency;
    sip->phase = buf->phase;
    sip->startTime = buf->startTime;
    sip->stopTime = buf->stopTime;
    sip->targetRef.index = buf->targetID;
    sip->interpolatorRef.index = buf->interpolatorID;
    sip->nextControllerRef.index = buf->nextControllerID;

    if (parent != NIF_NPOS) {
        NiObjectNET* p = hdr->GetBlock<NiObjectNET>(parent);
        p->controllerRef.index = newid;
    }
    return newid;
};

NIFLY_API int setController(void* nifref, uint32_t id, uint32_t controller_id) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiObjectNET* node = hdr->GetBlock<NiObjectNET>(id);
    node->controllerRef.index = controller_id;
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


NIFLY_API int getExtraData(void* nifref, uint32_t id,
    const char* extraDataBlockType, const char* extraDataName, uint32_t targetIndex) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiObjectNET* node = hdr->GetBlock<NiObjectNET>(id);

    int i = 0;
    if (!node) {
        niflydll::LogWrite("Node ID does not exist");
        return NIF_NPOS;
    }
    for (auto& ed : node->extraDataRefs) {
        NiExtraData* edBlock = hdr->GetBlock<NiExtraData>(ed.index);
        if (edBlock
                && (!extraDataBlockType || (strcmp(edBlock->GetBlockName(), extraDataBlockType) == 0))
                && (!extraDataName || (edBlock->name.get() == extraDataName))) {
            if (targetIndex == i) {
                return ed.index;
            };
            i++;
        }
    }
    return NIF_NPOS;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// Add after the existing getBGExtraData function (around line 3700)

// Block getter function for BSBehaviorGraphExtraData (for getBlock() API)
int getBSBehaviorGraphExtraData(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSBehaviorGraphExtraData* bgData = hdr->GetBlock<BSBehaviorGraphExtraData>(blockID);
    BSBehaviorGraphExtraDataBuf* buf = static_cast<BSBehaviorGraphExtraDataBuf*>(inbuf);

    if (!bgData) {
        niflydll::LogWrite("getBSBehaviorGraphExtraData not passed a BSBehaviorGraphExtraData node");
        return 1;
    }

    CheckBuf(buf, BUFFER_TYPES::BSBehaviorGraphExtraDataBufType, BSBehaviorGraphExtraDataBuf);

    buf->nameID = bgData->name.GetIndex();
    buf->behaviorGraphFileID = bgData->behaviorGraphFile.GetIndex();
    buf->controlsBaseSkeleton = bgData->controlsBaseSkel;

    return 0;
}

// Creator function (for addBlock() API)
int addBSBehaviorGraphExtraData(void* nifref, const char* name, void* b, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    BSBehaviorGraphExtraDataBuf* buf = static_cast<BSBehaviorGraphExtraDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::BSBehaviorGraphExtraDataBufType, BSBehaviorGraphExtraDataBuf);

    auto bgData = std::make_unique<BSBehaviorGraphExtraData>();
    if (name) bgData->name.get() = name;
    bgData->behaviorGraphFile = hdr->GetStringById(buf->behaviorGraphFileID);
    bgData->controlsBaseSkel = buf->controlsBaseSkeleton;

    uint32_t newid = NIF_NPOS;
    if (parent != NIF_NPOS) {
        NiAVObject* p = hdr->GetBlock<NiAVObject>(parent);
        if (p) {
            newid = nif->AssignExtraData(p, std::move(bgData));
            return newid;
        }
    }

    // No parent supplied (or parent invalid) -> just add the block to header
    newid = hdr->AddBlock(std::move(bgData));
    return newid;
}

// Block getter function for NiStringExtraData (for getBlock() API)
int getNiStringExtraData(void* nifref, uint32_t blockID, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiStringExtraData* strData = hdr->GetBlock<NiStringExtraData>(blockID);
    NiStringExtraDataBuf* buf = static_cast<NiStringExtraDataBuf*>(inbuf);

    if (!strData) {
        niflydll::LogWrite("getNiStringExtraData not passed a NiStringExtraData node");
        return 1;
    }

    CheckBuf(buf, BUFFER_TYPES::NiStringExtraDataBufType, NiStringExtraDataBuf);

    buf->nameID = strData->name.GetIndex();
    buf->stringDataID = strData->stringData.GetIndex();

    return 0;
}

// Creator function (for addBlock() API)
int addNiStringExtraData(void* nifref, const char* name, void* b, uint32_t parent) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiStringExtraDataBuf* buf = static_cast<NiStringExtraDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiStringExtraDataBufType, NiStringExtraDataBuf);

    auto strData = std::make_unique<NiStringExtraData>();
    if (name) strData->name.get() = name;
    strData->stringData = hdr->GetStringById(buf->stringDataID);

    uint32_t newid = NIF_NPOS;
    if (parent != NIF_NPOS) {
        NiAVObject* p = hdr->GetBlock<NiAVObject>(parent);
        if (p) {
            newid = nif->AssignExtraData(p, std::move(strData));
            return newid;
        }
    }

    // No parent supplied (or parent invalid) -> just add the block to header
    newid = hdr->AddBlock(std::move(strData));
    return newid;
}

int getAVObjectPalette(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiDefaultAVObjectPalette* op = hdr->GetBlock<nifly::NiDefaultAVObjectPalette>(id);
    NiDefaultAVObjectPaletteBuf* buf = static_cast<NiDefaultAVObjectPaletteBuf*>(inbuf);

    CheckID(op);
    CheckBuf(buf, BUFFER_TYPES::NiDefaultAVObjectPaletteBufType, NiDefaultAVObjectPaletteBuf);

    buf->sceneID = op->sceneRef.index;
    buf->objCount = op->objects.size();

    return 0;
}

NIFLY_API int getAVObjectPaletteObject(
    void* nifref, uint32_t paletteID, int objindex, int namesize, char* name, uint32_t& objid)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiDefaultAVObjectPalette* op = hdr->GetBlock<nifly::NiDefaultAVObjectPalette>(paletteID);

    CheckID(op);
    if (objindex < 0 || objindex >= int(op->objects.size())) {
        niflydll::LogWriteEf("%s: no object %d in the palette.", __FUNCTION__, objindex);
        return 1;
    }
    objid = op->objects[objindex].objectRef.index;
    copy_out(name, namesize, op->objects[objindex].name.get());
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int addAVObjectPalette(void* nifref, const char* name, void* b, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiDefaultAVObjectPaletteBuf* buf = static_cast<NiDefaultAVObjectPaletteBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiDefaultAVObjectPaletteBufType, NiDefaultAVObjectPaletteBuf);

    auto sh = std::make_unique<NiDefaultAVObjectPalette>();
    sh->sceneRef.index = buf->sceneID;

    int newid = hdr->AddBlock(std::move(sh));

    if (parent != NIF_NPOS) {
        NiControllerManager* p = hdr->GetBlock<NiControllerManager>(parent);
        p->objectPaletteRef.index = newid;
    }

    return newid;
}

NIFLY_API int addAVObjectPaletteObject(
    void* nifref, uint32_t paletteID, char* name, int objid)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiDefaultAVObjectPalette* op = hdr->GetBlock<nifly::NiDefaultAVObjectPalette>(paletteID);

    AVObject obj;
    obj.name = std::string(name);
    obj.objectRef.index = objid;
    op->objects.push_back(obj);
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


int getNiTextKeyExtraData(void* nifref, uint32_t id, void* inbuf) {
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTextKeyExtraData* tk = hdr->GetBlock<nifly::NiTextKeyExtraData>(id);
    NiTextKeyExtraDataBuf* buf = static_cast<NiTextKeyExtraDataBuf*>(inbuf);

    CheckID(tk);
    CheckBuf(buf, BUFFER_TYPES::NiTextKeyExtraDataBufType, NiTextKeyExtraDataBuf);

    buf->nameID = tk->name.GetIndex();
    buf->textKeyCount = tk->textKeys.size();

    return 0;
}

NIFLY_API int getNiTextKey(
    void* nifref, uint32_t tkedID, int keyindex, void* b)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTextKeyExtraData* tk = hdr->GetBlock<nifly::NiTextKeyExtraData>(tkedID);
    TextKeyBuf* buf = static_cast<TextKeyBuf*>(b);

    buf->time = tk->textKeys[keyindex].time;
    buf->valueID = tk->textKeys[keyindex].value.GetIndex();
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

int addNiTextKeyExtraData(void* nifref, const char* name, void* b, uint32_t parent)
{
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    NiTextKeyExtraDataBuf* buf = static_cast<NiTextKeyExtraDataBuf*>(b);

    CheckBuf(buf, BUFFER_TYPES::NiTextKeyExtraDataBufType, NiTextKeyExtraDataBuf);

    auto sh = std::make_unique<NiTextKeyExtraData>();
    if (name) sh->name = std::string(name);

    int newid = hdr->AddBlock(std::move(sh));

    if (parent != NIF_NPOS) {
        NiControllerSequence* p = hdr->GetBlock<NiControllerSequence>(parent);
        p->textKeyRef.index = newid;
    }

    return newid;
}

NIFLY_API int addTextKey(void* nifref, uint32_t tkedID, float time, const char* name)
{
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(nifref);
    NiHeader* hdr = &nif->GetHeader();
    nifly::NiTextKeyExtraData* tk = hdr->GetBlock<nifly::NiTextKeyExtraData>(tkedID);

    NiTextKey key;
    key.time = time;
    key.value.get() = name;
    tk->textKeys.push_back(key);
    return 0;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


// Getter functions match 1:1 with BUFFER_TYPES
typedef int (*BlockGetterFunction)(void* nifref, uint32_t blockID, void* buf);
BlockGetterFunction getterFunctions[] = {
    getNodeProperties,
    getNiShape,
    getCollisionObject,
    getCollisionObject,
    getCollisionObject,
    getCollisionObject,
    getRigidBodyProps,
    getRigidBodyProps,
    getCollBoxShapeProps,
    getControllerManager,
    getControllerSequence,
    getTransformInterpolator,
    getTransformData,
    nullptr, // NiControllerLinkBufType
    getInvMarker, // BSInvMarkerBufType
    getBSXFlags,
    getMultiTargetTransformController,
    getNiSingleInterpController,
    getCollisionObject, // bhkCollisionObjectBufType
    getCollCapsuleShapeProps, //bhkCapsuleShapeBufType,
    getCollConvexTransformShapeProps, //bhkConvexTransformShapeBufType,
    getCollConvexVertsShapeProps, //bhkConvexVerticesShapeBufType,
    getCollListShapeProps, //bhkListShapeBufTYpe
    getBlendCollisionObject, //bhkBlendCollisionObjectBufType
    getRagdollConstraint, //bhkRagdollConstraintBufType
    getSimpleShapePhantom, //bhkSimpleShapePhantomBufType
    getCollSphereShapeProps, //bhkSphereShapeBufType
    getBSMeshLODTriShape,
    getNiShader, //NiShaderBufType
    getNiAlphaProperty, //NiAlphaPropertyBuf
    getNiShape, //BSDynamicTriShapeBufType,
    getNiShape, //BSTriShapeBufType,
    getNiShape, //BSSubIndexTriShape
    getNiShader, //BSEffectShaderPropertyBufType
    getNiShape, //NiTriStripsBufType
    getBSLODTriShape, //BSLODTriShape
    getNiShader,  //BSLightingShaderProperty
    getNiShader,  //BSShaderPPLightingProperty
    getNiShape, //NiTriShape
    getNiSingleInterpController, // getEffectShaderPropertyColorController,
    getNiPoint3Interpolator,
    getNiPosData,
    getNiSingleInterpController, // getEffectShaderPropertyFloatController,
    getNiFloatInterpolator,
    getNiFloatData,
    getNiBlendInterpolator, // NiBlendPoint3InterpolatorBufType
    getNiBlendInterpolator, // NiBlendFloatInterpolator
    getAVObjectPalette,
    getNiTextKeyExtraData,
    getNiSingleInterpController, // getBSNiAlphaPropertyTestRefController,
    getNiSingleInterpController, // getBSLSPColorController,
    getNiSingleInterpController,
    getNiSingleInterpController, // BSLightingShaderPropertyFloatController
    getNiBlendInterpolator, 
    getNiBlendInterpolator, // NiBlendBoolInterpolator
    getNiBlendInterpolator, // NiBlendTransformInterpolator
	getNiBoolInterpolator, // NiBoolInterpolator
    getNiSingleInterpController, // NiBoolInterpController
    getNiSingleInterpController, // NiVisController
    getBSValueNode, 
	getBSBound,
    getBSBoneLODExtraData,
    getNiIntegerExtraData,
    getBSBehaviorGraphExtraData,
    getNiStringExtraData,
    nullptr, // BSClothExtraDataBufType
    getBSFurnitureMarkerNode,
    getbhkNPCollisionObject,
    getbhkPhysicsSystem,
    getCollMoppShapeProps, //bhkMoppBvTreeShapeBufType
    getCollPackedStripsShapeProps, //bhkPackedNiTriStripsShapeBufType
    getCollCompressedMeshShapeProps, //bhkCompressedMeshShapeBufType
    getBSDecalPlacementVectorExtraData, //BSDecalPlacementVectorExtraDataBufType
    getNiSwitchNode, //NiSwitchNodeBufType
    getBSMultiBoundNode, //BSMultiBoundNodeBufType
    getBSMultiBound, //BSMultiBoundBufType
    getBSMultiBoundOBB, //BSMultiBoundOBBBufType
    getNiIntegersExtraData, //NiIntegersExtraDataBufType
    getBoneTranslations, //BoneTranslationsBufType
    getNiBoolData, //NiBoolDataBufType
    nullptr //END
};

// One slot per BUFFER_TYPES value, plus the nullptr END sentinel.
static_assert(std::size(getterFunctions) == BUFFER_TYPES_COUNT + 1,
    "getterFunctions must line up 1:1 with BUFFER_TYPES");

/* The dispatch-table slot for a buffer's type, or nullptr (logged) when the buffer is null,
   its type is out of range, or that type has no function in the table. */
template <typename F, size_t N>
static F dispatchSlot(F (&table)[N], const void* buf, const char* op) {
    if (!buf) {
        niflydll::LogWriteEf("%s called with a null buffer.", op);
        return nullptr;
    }
    uint16_t bt = static_cast<const BlockBuf*>(buf)->bufType;
    if (bt >= BUFFER_TYPES_COUNT) {
        niflydll::LogWriteEf("%s called with unknown buffer type %d.", op, int(bt));
        return nullptr;
    }
    if (!table[bt])
        niflydll::LogWriteEf("NYI Unimplemented function %s of type %d", op, int(bt));
    return table[bt];
}

NIFLY_API int getBufferTypeCount()
/* Number of BUFFER_TYPES values the DLL knows. Lets the Python side check its hand-kept copy. */
{
    NIFLY_GUARD_BEGIN
    return BUFFER_TYPES_COUNT;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

NIFLY_API int getBlock(void* nifref, uint32_t blockID, void* buf)
/* Read block properties for any type of block. buf must be the appropriate type of buffer
    for the block type.

    Returns: 0 if block found and read; non-zero if not.
    */
{
    NIFLY_GUARD_BEGIN
    BlockGetterFunction fn = dispatchSlot(getterFunctions, buf, "GET");
    if (!fn) return NIF_NPOS;
    return fn(nifref, blockID, buf);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
};


// Setter functions match 1:1 with BUFFER_TYPES
typedef int (*BlockSetterFunction)(void* nifref, uint32_t blockID, void* buf);
BlockSetterFunction setterFunctions[] = {
    setNodeByID,
    setNiShape, // NiShape
    setCollision, //NiCollisionObjectBufType,
    setCollision, //bhkNiCollisionObjectBufType,
    setCollision, //bhkPCollisionObjectBufType,
    setCollision, //bhkSPCollisionObjectBufType,
    setRigidBody, //bhkRigidBodyBufType,
    setRigidBody, //bhkRigidBodyTBufType,
    nullptr, //bhkBoxShapeBufType,
    nullptr, //NiControllerManagerBufType,
    assignControllerSequence, //NiControllerSequenceBufType,
    setTransformInterpolator, //NiTransformInterpolatorBufType,
    nullptr, //NiTransformDataBufType,
    nullptr, //NiControllerLinkBufType,
    nullptr, //BSInvMarkerBufType,
    nullptr, //BSXFlagsBufType,
    nullptr, //NiMultiTargetTransformControllerBufType,
    nullptr, //NiTransformControllerBufType
    setCollision, // bhkCollisionObjectBufType
    nullptr, //bhkCapsuleShapeBufType,
    nullptr, //bhkConvexTransformShapeBufType,
    nullptr, //bhkConvexVerticesShapeBufType,
    nullptr, //bhkListShapeBufTYpe
    nullptr, //bhkBlendCollisionObjectBufType
    nullptr, //bhkRagdollConstraintBufType
    nullptr, //bhkSimpleShapePhantomBufType
    nullptr, //bhkSphereShapeBufType
    setNiShape, //BSMeshLODTriShapeBufType
    setNiShader, //NiShaderBufType
    nullptr, //NiAlphaPropertyBufType
    setNiShape, //BSDynamicTriShapeBufType,
    setNiShape, //BSTriShapeBufType,
    nullptr, //BSSubIndexTriShape
    // This slot was missing, shifting every setter after it one type down (BSLODTriShape got
    // setNiShader, NiTriShape got nothing, bhkNPCollisionObject got setbhkPhysicsSystem...).
    // Left unimplemented as it effectively was; setNiShader does accept this buffer type.
    nullptr, //BSEffectShaderPropertyBufType
    nullptr, //NiTriStripsBufType
    setNiShape, //BSLODTriShape
    setNiShader,  //BSLightingShaderProperty
    setNiShader,  //BSShaderPPLightingProperty
    setNiShape, //NiTriShape
    nullptr, //getEffectShaderPropertyColorController,
    nullptr, //NiPoint3InterpolatorBufType
    nullptr, //NiPosData
    nullptr, //BSEffectShaderPropertyFloatController
    nullptr, //getNiFloatInterpolator
    nullptr, //getNiFloatData
    nullptr, //NiBlendPoint3InterpolatorBuf
    nullptr, //NiBlendFloatInterpolatorBuf
    nullptr, //AVObjectPalette,
    nullptr, //NiTextKeyExtraData,
    nullptr, //BSNiAlphaPropertyTestRefController
    nullptr, //BSLightingShaderPropertyColorController
    nullptr, //NiSingleInterpControllerBufType,
    nullptr, //BSLightingShaderPropertyFloatControllerBufType,
    nullptr, //NiBlendInterpolatorBufType,
    nullptr, //NiBlendBoolInterpolatorBufType,
    nullptr, //NiBlendTransformInterpolatorBufTYpe,
	nullptr, //NiBoolInterpolatorBufType
	nullptr, //NiBoolInterpControllerBufType,
	nullptr, //NiVisControllerBufType
    nullptr, //BSValueNodeBufType
    nullptr, //BSBoundsBufType
    nullptr, //BSBoneLODExtraData
	nullptr, //NiIntegerExtraData
	nullptr, //BSBehaviorGraphExtraData
    nullptr, //NiStringExtraData
    nullptr, //BSClothExtraDataBufType
    nullptr, //BSFurnitureMarkerNodeBufType
    setbhkNPCollisionObject,
    setbhkPhysicsSystem,
    nullptr, //bhkMoppBvTreeShapeBufType (set via setCollMoppCode)
    nullptr, //bhkPackedNiTriStripsShapeBufType (set via setCollPackedStrips*)
    nullptr, //bhkCompressedMeshShapeBufType (set via setCollCompressedMesh*)
    nullptr, //BSDecalPlacementVectorExtraDataBufType (set via addDecalVector*)
    nullptr, //NiSwitchNodeBufType (created via addNiSwitchNode)
    nullptr, //BSMultiBoundNodeBufType (created via addBSMultiBoundNode)
    nullptr, //BSMultiBoundBufType (created via addBSMultiBound)
    nullptr, //BSMultiBoundOBBBufType (created via addBSMultiBoundOBB)
    nullptr, //NiIntegersExtraDataBufType (values set via setNiIntegersExtraDataValues)
    nullptr, //BoneTranslationsBufType (entries set via setBoneTranslationsData)
    nullptr, //NiBoolDataBufType (keys added via addAnimKeyLinear)
    nullptr //END
};

static_assert(std::size(setterFunctions) == BUFFER_TYPES_COUNT + 1,
    "setterFunctions must line up 1:1 with BUFFER_TYPES");

NIFLY_API int setBlock(void* f, int id, void* buf)
/* Set the properties of block with id "id".
    Caller must ensure the buf is the correct type for the node.
    Returns 0 for success, non-zero for errors.
*/
{
    NIFLY_GUARD_BEGIN
    BlockSetterFunction fn = dispatchSlot(setterFunctions, buf, "SET");
    if (!fn) return NIF_NPOS;
    return fn(f, id, buf);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// Creator functions match 1:1 with BUFFER_TYPES
typedef int (*BlockCreatorFunction)(void* nifref, const char* name, void* buf, uint32_t parent);
BlockCreatorFunction creatorFunctions[] = {
    createNode,
    nullptr, // NiShape
    addCollision, //NiCollisionObjectBufType,
    addCollision, //bhkNiCollisionObjectBufType,
    addCollision, //bhkPCollisionObjectBufType,
    addCollision, //bhkSPCollisionObjectBufType,
    addRigidBody, //bhkRigidBodyBufType,
    addRigidBody, //bhkRigidBodyTBufType,
    addCollBoxShape, //bhkBoxShapeBufType,
    addControllerManager, //NiControllerManagerBufType,
    addControllerSequence, //NiControllerSequenceBufType,
    addTransformInterpolator, //NiTransformInterpolatorBufType,
    addTransformData, //NiTransformDataBufType,
    addControlledBlock, //NiControllerLinkBufType,
    setInvMarker, //BSInvMarkerBufType,
    setBSXFlags, //BSXFlagsBufType,
    addMultiTargetTransformController, //NiMultiTargetTransformControllerBufType,
    addNiSingleInterpController, //NiTransformControllerBufType, 
    addCollision, // bhkCollisionObjectBufType
    addCollCapsuleShape, //bhkCapsuleShapeBufType,
    addCollConvexTransformShape, //bhkConvexTransformShapeBufType,
    addCollConvexVertsShape, //bhkConvexVerticesShapeBufType,
    addCollListShape, //bhkListShapeBufTYpe
    addBlendCollisionObject, //bhkBlendCollisionObjectBufType
    addRagdollConstraint, //bhkRagdollConstraintBufType
    addSimpleShapePhantom, //bhkSimpleShapePhantomBufType
    addCollSphereShape, //bhkSphereShapeBufType
    nullptr, // BSMeshLODTriShapeBufType
    addNiShader,  //NiShaderBufType
    setNiAlphaProperty, //NiAlphaPropertyBuf
    nullptr, //BSDynamicTriShapeBufType,
    nullptr, //BSTriShapeBufType,
    nullptr, //BSSubIndexTriShape
    addNiShader, //BSEffectShaderProperty
    nullptr, //NiTriStripsBufType
    nullptr, //BSLODTriShape
    addNiShader,  //BSLightingShaderProperty
    addNiShader,  //BSShaderPPLightingProperty
    nullptr, //NiTriShape
    addNiSingleInterpController, //EffectShaderPropertyColorController,
    addNiPoint3Interpolator, //NiPoint3InterpolatorBufType
    addNiPosData, //NiPosData
    addNiSingleInterpController, //BSEffectShaderPropertyFloatController
    addNiFloatInterpolator, //getNiFloatInterpolator
    addNiFloatData, //getNiFloatData
    addNiBlendInterpolator, //NiBlendPoint3InterpolatorBuf
    addNiBlendInterpolator, //NiBlendFloatInterpolatorBuf
    addAVObjectPalette,
    addNiTextKeyExtraData,
    addNiSingleInterpController, // BSNiAlphaPropertyTestRefController,
    addNiSingleInterpController, // BSLightingShaderPropertyColorController
    nullptr, // addNiSingleInterpController abstract class
    addNiSingleInterpController, // BSLightingShaderPropertyFloatController
    nullptr, // NiBlendInterpolator abstract type
    addNiBlendInterpolator, // NiBlendBoolInterpolator
    addNiBlendInterpolator, // NiBlendTransformInterpolator
    addNiBoolInterpolator, // NiBoolInterpolator
    addNiSingleInterpController, // NiBoolInterpController
    addNiSingleInterpController, // NiVisController
    addBSValueNode,
    addBSBound,
    addBSBoneLODExtraData,
    addNiIntegerExtraData,
    addBSBehaviorGraphExtraData,
    addNiStringExtraData,
    nullptr, //BSClothExtraDataBufType
    addBSFurnitureMarkerNode,
    addbhkNPCollisionObject,
    addbhkPhysicsSystem,
    addCollMoppShape, //bhkMoppBvTreeShapeBufType
    addCollPackedStripsShape, //bhkPackedNiTriStripsShapeBufType
    addCollCompressedMeshShape, //bhkCompressedMeshShapeBufType
    addBSDecalPlacementVectorExtraData, //BSDecalPlacementVectorExtraDataBufType
    addNiSwitchNode, //NiSwitchNodeBufType
    addBSMultiBoundNode, //BSMultiBoundNodeBufType
    addBSMultiBound, //BSMultiBoundBufType
    addBSMultiBoundOBB, //BSMultiBoundOBBBufType
    addNiIntegersExtraData, //NiIntegersExtraDataBufType
    addBoneTranslations, //BoneTranslationsBufType
    addNiBoolData, //NiBoolDataBufType
    nullptr //end
};


static_assert(std::size(creatorFunctions) == BUFFER_TYPES_COUNT + 1,
    "creatorFunctions must line up 1:1 with BUFFER_TYPES");

NIFLY_API int addBlock(void* f, const char* name, void* buf, int parent) {
    NIFLY_GUARD_BEGIN
    /* Add a block to the nif, type defined in the buffer.
        Returns ID of the new block.
    */
    BlockCreatorFunction fn = dispatchSlot(creatorFunctions, buf, "ADD");
    if (!fn) return NIF_NPOS;
    return fn(f, name, buf, parent);
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}


/* ============================================================================
   STARFIELD — BSGeometry / external .mesh data

   A Starfield BSGeometry is a NiShape holding one BSGeometryMesh per LOD slot.
   Each slot carries an external .mesh path (meshName) but NO geometry until the
   .mesh bytes are loaded. Flow: get the path(s) -> Python resolves each to a
   loose .mesh -> loadBSGeometryMeshData(bytes) -> the existing getVertsForShape/
   getTriangles/getNormalsForShape/getUVs then work (BSGeometry routes them
   through GetGeometryData). nifly applies havokScale (69.969) on load, so
   positions come back in game units, same regime as Skyrim/FO4.
   ============================================================================ */

// Safe downcast: a NiShape* to BSGeometry* only when the block really is one.
// Follows the wrapper's existing strcmp(GetBlockName()) idiom (no RTTI dependency).
static nifly::BSGeometry* asBSGeometry(void* theShape) {
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    if (shape && strcmp(shape->GetBlockName(), "BSGeometry") == 0)
        return static_cast<nifly::BSGeometry*>(shape);
    return nullptr;
}

// Puts a BSGeometry's selected LOD slot back when it goes out of scope. nifly's path and
// .mesh save functions step through the slots and end with ReleaseMesh(), which selects slot 0;
// a caller reading slot 2 would get slot 0's data from then on.
class KeepSelectedMesh {
    nifly::BSGeometry* geom;
    int selected = 0;
public:
    explicit KeepSelectedMesh(nifly::BSGeometry* g) : geom(g) {
        // nifly doesn't expose the selected slot; it's the one GetGeomData() answers with.
        const nifly::NiGeometryData* current = geom->GetGeomData();
        for (int i = 0; i < geom->MeshCount(); i++) {
            if (&geom->SelectMesh((uint8_t)i)->meshData == current) {
                selected = i;
                break;
            }
        }
        geom->SelectMesh((uint8_t)selected);
    }
    ~KeepSelectedMesh() { geom->SelectMesh((uint8_t)selected); }
    KeepSelectedMesh(const KeepSelectedMesh&) = delete;
    KeepSelectedMesh& operator=(const KeepSelectedMesh&) = delete;
};

// Number of mesh (LOD) slots on a BSGeometry. 0 if the shape isn't a BSGeometry.
NIFLY_API int getBSGeometryMeshCount(void* theNif, void* theShape) {
    NIFLY_GUARD_BEGIN
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    return geom ? geom->MeshCount() : 0;
    NIFLY_GUARD_END(0)
}

// The external .mesh path (meshName) for LOD slot 'whichMesh'. Fills 'buf' (NUL-
// terminated) and returns the full path length (may exceed buflen-1 -> caller can
// resize and retry). Returns 0 if not a BSGeometry / slot out of range.
NIFLY_API int getBSGeometryMeshPath(void* theNif, void* theShape, int whichMesh,
                                    char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom) { if (buflen > 0) buf[0] = 0; return 0; }

    KeepSelectedMesh keep(geom);
    std::vector<std::reference_wrapper<std::string>> refs =
        nif->GetExternalGeometryPathRefs(shape);
    if (whichMesh < 0 || whichMesh >= (int)refs.size()) {
        if (buflen > 0) buf[0] = 0;
        return 0;
    }
    return copy_out(buf, buflen, refs[whichMesh].get());
    NIFLY_GUARD_END(0)
}

// 1 if the BSGeometry stores its mesh data inline in the NIF (flag 0x200), else 0.
NIFLY_API int getBSGeometryInternalFlag(void* theNif, void* theShape) {
    NIFLY_GUARD_BEGIN
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    return (geom && geom->HasInternalGeomData()) ? 1 : 0;
    NIFLY_GUARD_END(0)
}

// Load external .mesh bytes into LOD slot 'whichMesh' and select that slot, so the
// standard geometry accessors read from it. Returns 1 on success, 0 on failure.
NIFLY_API int loadBSGeometryMeshData(void* theNif, void* theShape, int whichMesh,
                                     const char* bytes, int len) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom) return 0;

    std::string data(bytes, len);
    std::istringstream stream(data, std::ios::binary);
    bool ok = nif->LoadExternalShapeData(shape, stream, (uint8_t)whichMesh);
    if (ok) geom->SelectMesh((uint8_t)whichMesh);
    return ok ? 1 : 0;
    NIFLY_GUARD_END(0)
}

// Select a LOD slot so subsequent getVertsForShape/getTriangles/etc. read from it.
NIFLY_API void selectBSGeometryMesh(void* theNif, void* theShape, int whichMesh) {
    NIFLY_GUARD_BEGIN
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (geom) geom->SelectMesh((uint8_t)whichMesh);
    NIFLY_GUARD_END_VOID
}

// Serialize a BSGeometry LOD slot's mesh data to the external-.mesh byte layout and copy
// it into 'buf'. Regenerates meshlets + cull data first (Starfield requires them; nifly's
// onlyIfMissing keeps any already present). Returns the total byte length -- which may
// exceed buflen, so the caller can size a buffer with a length-only first call (buf=NULL /
// buflen=0), then call again to fill it (the getTriangles two-pass idiom). Meshlet
// generation runs once and is a no-op on the second pass, so both passes serialize the
// same bytes. Returns 0 if the shape isn't a BSGeometry or the slot is out of range.
NIFLY_API int saveBSGeometryMeshData(void* theNif, void* theShape, int whichMesh,
                                     char* buf, int buflen) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom || whichMesh < 0 || whichMesh >= geom->MeshCount()) return 0;

    KeepSelectedMesh keep(geom);
    geom->GenerateMeshlets();   // maxVerts=128, maxPrims=128, onlyIfMissing=true
    std::ostringstream stream(std::ios::binary);
    if (!nif->SaveExternalShapeData(shape, stream, (uint8_t)whichMesh)) return 0;

    std::string data = stream.str();
    int n = (int)data.size();
    if (buf && buflen > 0) {
        int copy = (n < buflen) ? n : buflen;
        for (int i = 0; i < copy; i++) buf[i] = data[i];
    }
    return n;
    NIFLY_GUARD_END(0)
}

// Set the external .mesh path (meshName) for LOD slot 'whichMesh'. This is the path
// the NIF's BSGeometry references; the actual .mesh bytes are written separately via
// saveBSGeometryMeshData. Uses the same writable string refs as the getter. Returns 1
// on success, 0 if not a BSGeometry / slot out of range.
NIFLY_API int setBSGeometryMeshName(void* theNif, void* theShape, int whichMesh,
                                    const char* name) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom) return 0;

    KeepSelectedMesh keep(geom);
    std::vector<std::reference_wrapper<std::string>> refs =
        nif->GetExternalGeometryPathRefs(shape);
    if (whichMesh < 0 || whichMesh >= (int)refs.size()) return 0;
    refs[whichMesh].get() = name ? std::string(name) : std::string();
    return 1;
    NIFLY_GUARD_END(0)
}

// Add a LOD slot to a BSGeometry, filled from the given geometry the same way
// createNifShapeFromData fills slot 0 (tangents computed, per-mesh scale set). The new slot
// is selected. Set its meshName, colors and weights with the slot-taking setters. uvs and
// norms may be null. Returns the new slot's index, or -1 if the shape isn't a BSGeometry.
NIFLY_API int addBSGeometryMesh(void* theNif, void* theShape,
                                const Vector3* verts, int vertCount,
                                const Triangle* tris, int triCount,
                                const Vector2* uvs, const Vector3* norms) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom || vertCount <= 0) return -1;

    std::vector<Vector3> v(verts, verts + vertCount);
    std::vector<Triangle> t(tris, tris + triCount);
    std::vector<Vector2> uv;
    if (uvs) uv.assign(uvs, uvs + vertCount);
    std::vector<Vector3> n;
    if (norms) n.assign(norms, norms + vertCount);

    FillExternalMesh(geom->AddMesh(), nif->GetHeader().GetVersion(),
                     &v, &t, uvs ? &uv : nullptr, norms ? &n : nullptr);
    return geom->MeshCount() - 1;
    NIFLY_GUARD_END(NIFLY_EXCEPTION_ERR)
}

// Prepare LOD slot 'whichMesh' of a skinned BSGeometry for weights: select it, set how many
// bone influences its .mesh stores per vertex, and zero its weight slots. Each slot's .mesh
// carries its own weights; skinBSGeometry does this for the slot selected when it runs.
// Follow with setBSGeometryVertWeights, which writes to the selected slot. Returns 1 on
// success.
NIFLY_API int setBSGeometryWeightsPerVertex(void* theNif, void* theShape, int whichMesh,
                                            int weightsPerVertex) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom || whichMesh < 0 || whichMesh >= geom->MeshCount()) return 0;

    nifly::BSGeometryMesh* mesh = geom->SelectMesh((uint8_t)whichMesh);
    if (!mesh) return 0;
    mesh->meshData.nWeightsPerVert = (weightsPerVertex > 0) ? (uint32_t)weightsPerVertex : 4;
    nif->ClearShapeVertWeights(shape->name.get());
    return 1;
    NIFLY_GUARD_END(0)
}

// Set the tangents for LOD slot 'whichMesh'. tangents = count Vector3 (unit tangents);
// tangentWs = count bytes, the 2-bit bitangent-sign W of each tangent (1 or 3 in the
// packed UDEC3.W; pass 1 if unknown). nifly packs both into the .mesh on save. These
// have no read counterpart on the generic accessors, hence a dedicated setter. Returns
// 1 on success.
NIFLY_API int setBSGeometryTangents(void* theNif, void* theShape, int whichMesh,
                                    Vector3* tangents, uint8_t* tangentWs, int count) {
    NIFLY_GUARD_BEGIN
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom || whichMesh < 0 || whichMesh >= geom->MeshCount()) return 0;
    nifly::BSGeometryMesh* mesh = geom->SelectMesh((uint8_t)whichMesh);
    if (!mesh) return 0;

    auto& md = mesh->meshData;
    md.tangents.assign(tangents, tangents + count);
    md.tangentWs.resize(count);
    for (int i = 0; i < count; i++)
        md.tangentWs[i] = tangentWs ? tangentWs[i] : 1;
    return 1;
    NIFLY_GUARD_END(0)
}

// Get the per-vertex colors of the currently-selected LOD mesh. The .mesh's colors live in
// BSGeometryMeshData::vColors (ByteColor4), NOT the inherited NiGeometryData::vertexColors that
// the generic getColorsForShape reads -- so a BSGeometry needs this dedicated reader or every
// color comes back black. Mirrors setBSGeometryColors's straight RGBA byte mapping. Fills up to
// 'count' Color4 (float RGBA 0..1); returns the number of colors available.
NIFLY_API int getBSGeometryColors(void* theNif, void* theShape, Color4* colors, int count) {
    NIFLY_GUARD_BEGIN
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom) return 0;
    nifly::BSGeometryMeshData* md = static_cast<nifly::BSGeometryMeshData*>(geom->GetGeomData());
    if (!md) return 0;
    int n = (int)md->vColors.size();
    for (int i = 0; i < n && i < count; i++) {
        colors[i].r = md->vColors[i].r / 255.0f;
        colors[i].g = md->vColors[i].g / 255.0f;
        colors[i].b = md->vColors[i].b / 255.0f;
        colors[i].a = md->vColors[i].a / 255.0f;
    }
    return n;
    NIFLY_GUARD_END(0)
}

// Set the per-vertex colors for LOD slot 'whichMesh'. colors = count Color4 (float RGBA,
// 0..1), converted to the .mesh's ByteColor4 (BGRA-order bytes are handled by nifly's
// Sync; we store straight RGBA bytes). Returns 1 on success.
NIFLY_API int setBSGeometryColors(void* theNif, void* theShape, int whichMesh,
                                  Color4* colors, int count) {
    NIFLY_GUARD_BEGIN
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom || whichMesh < 0 || whichMesh >= geom->MeshCount()) return 0;
    nifly::BSGeometryMesh* mesh = geom->SelectMesh((uint8_t)whichMesh);
    if (!mesh) return 0;

    auto clamp8 = [](float f) -> uint8_t {
        int v = (int)std::lround(f * 255.0f);
        if (v < 0) v = 0; if (v > 255) v = 255;
        return (uint8_t)v;
    };
    auto& md = mesh->meshData;
    md.vColors.resize(count);
    for (int i = 0; i < count; i++) {
        md.vColors[i].r = clamp8(colors[i].r);
        md.vColors[i].g = clamp8(colors[i].g);
        md.vColors[i].b = clamp8(colors[i].b);
        md.vColors[i].a = clamp8(colors[i].a);
    }
    return 1;
    NIFLY_GUARD_END(0)
}

/* ----------------------------------------------------------------------------
   Starfield BSGeometry skinning (write side)

   SF skinning has no NiNode bone refs. Bone NAMES live in a SkinAttach extra-data
   block; bind (skin-to-bone) transforms live in a BSSkin::BoneData indexed by
   position; per-vertex {boneIndex, weight} pairs live in the external .mesh
   (BSGeometryMeshData::skinWeights). nifly's CreateSkinning doesn't handle
   BSGeometry, so we assemble the skin instance ourselves.
   ---------------------------------------------------------------------------- */

// Create SF-style skinning on a BSGeometry: a BSSkin::Instance + BSSkin::BoneData with
// `nBones` identity binds, plus a SkinAttach extra-data block carrying the newline-separated
// bone-name list. Zeroes the per-vertex weight slots (nWeightsPerVert=4) so the .mesh writer
// emits them. Set binds with setBSGeometryBoneBind and weights with setBSGeometryVertWeights.
// Returns 1 on success, 0 if the shape isn't a BSGeometry.
NIFLY_API int skinBSGeometry(void* theNif, void* theShape, const char* boneNamesNL, int nBones,
                             int weightsPerVertex) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom) return 0;
    NiHeader& hdr = nif->GetHeader();

    // BSSkin::BoneData -- nBones identity binds (translations set later).
    auto boneData = std::make_unique<BSSkinBoneData>();
    boneData->nBones = (uint32_t)nBones;
    boneData->boneXforms.resize(nBones);
    uint32_t boneDataID = hdr.AddBlock(std::move(boneData));

    // BSSkin::Instance -- targets the root, references the bone data.
    auto skinInst = std::make_unique<BSSkinInstance>();
    skinInst->targetRef.index = hdr.GetBlockID(nif->GetRootNode());
    skinInst->dataRef.index = boneDataID;
    // SF keeps a boneRefs entry PER BONE even though every ref is empty -- the actual skeleton
    // bones live in an external skeleton.nif, not this file, so the names come from SkinAttach.
    // But the array length must still equal nBones: the Creation Kit walks boneRefs in lockstep
    // with the bone data when it opens an actor, and an empty (length-0) array runs the iterator
    // off the end -> "Invalid iterator" -> null-pointer crash. Fill nBones empty (NIF_NPOS) refs;
    // Sync preserves them for SF via SetKeepEmptyRefs. (Verified: vanilla naked_f has 38.)
    skinInst->boneRefs.SetKeepEmptyRefs(true);
    skinInst->boneRefs.SetSize((uint32_t)nBones);
    uint32_t skinInstID = hdr.AddBlock(std::move(skinInst));
    shape->SkinInstanceRef()->index = skinInstID;
    shape->SetSkinned(true);

    // Skinned shapes are frustum-culled by per-bone bounds, not the block-level volume, so the
    // block bound must never cull the (bone-driven, moving) mesh. Vanilla bodies set radius 0 +
    // boundMinMax all-FLT_MAX ("infinite"). This overrides the tight bind-space AABB that
    // PyniflyCreateShape computes for the static case -- that box would cull the body the moment
    // it animates out of bind pose (verified against vanilla naked_f.nif).
    const float fmax = std::numeric_limits<float>::max();
    const float infMinMax[6] = { fmax, fmax, fmax, fmax, fmax, fmax };
    geom->SetGeometryBounds(BoundingSphere(Vector3(0.0f, 0.0f, 0.0f), 0.0f), infMinMax);

    // SkinAttach extra data -- the bone-name list (SF has no NiNode bone refs). The extra-data
    // NAME must be "SkinBMP" (Skin Bone MaP): the engine locates the shape's bone map by this
    // name, and an unnamed SkinAttach leaves it unable to resolve the .mesh's weight indices ->
    // the body falls back to bind space (lying on its side) with garbage bone transforms
    // (spazzing). Verified against vanilla naked_f.nif.
    auto skinAttach = std::make_unique<SkinAttach>();
    skinAttach->name.get() = "SkinBMP";
    std::string all(boneNamesNL ? boneNamesNL : "");
    std::vector<std::string> names;
    size_t start = 0;
    while (start <= all.size()) {
        size_t nl = all.find('\n', start);
        if (nl == std::string::npos) {
            if (start < all.size()) names.push_back(all.substr(start));
            break;
        }
        names.push_back(all.substr(start, nl - start));
        start = nl + 1;
    }
    skinAttach->bones.resize((uint32_t)names.size());
    for (uint32_t i = 0; i < names.size(); i++)
        skinAttach->bones[i].get() = names[i];
    uint32_t attachID = hdr.AddBlock(std::move(skinAttach));
    shape->extraDataRefs.AddBlockRef(attachID);

    // BSXFlags on the root node: vanilla skinned bodies carry 0x10000 (65536). Add once if the
    // root doesn't already have one (a multi-part body skins several shapes but needs one BSX).
    NiNode* rootNode = nif->GetRootNode();
    if (rootNode) {
        bool hasBSX = false;
        for (auto& ref : rootNode->extraDataRefs) {
            NiExtraData* ed = hdr.GetBlock<NiExtraData>(ref.index);
            if (ed && std::string(ed->GetBlockName()) == "BSXFlags") { hasBSX = true; break; }
        }
        if (!hasBSX) {
            auto bsx = std::make_unique<BSXFlags>();
            bsx->name.get() = "BSX";
            bsx->integerData = 65536;
            uint32_t bsxID = hdr.AddBlock(std::move(bsx));
            rootNode->extraDataRefs.AddBlockRef(bsxID);
        }
    }

    // Set how many bone influences the .mesh stores per vertex (uniform for the whole shape).
    // Must precede ClearShapeVertWeights, which sizes each vertex's weight slots to this count
    // -- and SetShapeVertWeights then caps writes to it. Vanilla varies (body 6, hair 7); the
    // caller passes the max influence count its verts use. Guard to a sane floor of 4.
    if (auto* md = dynamic_cast<BSGeometryMeshData*>(geom->GetGeomData())) {
        md->nWeightsPerVert = (weightsPerVertex > 0) ? (uint32_t)weightsPerVertex : 4;
    }

    // Zero the per-vertex weight slots so SetShapeVertWeights can fill them.
    nif->ClearShapeVertWeights(shape->name.get());
    return 1;
    NIFLY_GUARD_END(0)
}

// Set the bind (skin-to-bone) transform for one bone on a skinned BSGeometry. The translation
// is divided by havokScale on write (inverse of the read path's multiply), so callers pass the
// bind in game units like the vertices. Rotation/scale are unit-invariant. Returns 1 on success.
NIFLY_API int setBSGeometryBoneBind(void* theNif, void* theShape, int boneIndex,
                                    const MatTransform& xf) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    if (!asBSGeometry(theShape)) return 0;
    NiHeader& hdr = nif->GetHeader();

    auto skinInst = hdr.GetBlock<BSSkinInstance>(shape->SkinInstanceRef());
    if (!skinInst) return 0;
    auto boneData = hdr.GetBlock<BSSkinBoneData>(skinInst->dataRef);
    if (!boneData || boneIndex < 0 || boneIndex >= (int)boneData->boneXforms.size()) return 0;

    const float havokScale = 69.969f;
    MatTransform t = xf;
    t.translation.x /= havokScale;
    t.translation.y /= havokScale;
    t.translation.z /= havokScale;
    boneData->boneXforms[boneIndex].boneTransform = t;
    return 1;
    NIFLY_GUARD_END(0)
}

// Set the per-vertex bone weights for one vertex of a skinned BSGeometry. boneIndices index
// the shape's bone list (SkinAttach order); weights are floats (normalized + quantized to the
// .mesh's uint16 by nifly). Routes through nifly's BSGeometry-aware SetShapeVertWeights.
// Returns 1 on success.
NIFLY_API int setBSGeometryVertWeights(void* theNif, void* theShape, int vertIndex,
                                       uint8_t* boneIndices, float* weights, int count) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    if (!asBSGeometry(theShape)) return 0;

    std::vector<uint8_t> ids(boneIndices, boneIndices + count);
    std::vector<float> ws(weights, weights + count);
    nif->SetShapeVertWeights(shape->name.get(), (uint16_t)vertIndex, ids, ws);
    return 1;
    NIFLY_GUARD_END(0)
}

// Recompute the per-bone bounding spheres in BSSkin::BoneData for a skinned BSGeometry. Each
// bone's sphere bounds the vertices weighted to it, expressed in that bone's local space
// (skin-to-bone bind applied). These are culling data the game -- and, more strictly, the
// Creation Kit -- reads on load; leaving them at the default zero radius crashes the CK when it
// opens an actor using the mesh. Call AFTER binds (setBSGeometryBoneBind) and weights
// (setBSGeometryVertWeights) are set. Verts are game units in md, binds are stored metric
// (translation /havokScale), so verts are divided by havokScale to match. Returns 1 on success.
NIFLY_API int updateBSGeometrySkinBounds(void* theNif, void* theShape) {
    NIFLY_GUARD_BEGIN
    NifFile* nif = static_cast<NifFile*>(theNif);
    nifly::NiShape* shape = static_cast<nifly::NiShape*>(theShape);
    nifly::BSGeometry* geom = asBSGeometry(theShape);
    if (!geom) return 0;
    NiHeader& hdr = nif->GetHeader();

    auto skinInst = hdr.GetBlock<BSSkinInstance>(shape->SkinInstanceRef());
    if (!skinInst) return 0;
    auto boneData = hdr.GetBlock<BSSkinBoneData>(skinInst->dataRef);
    if (!boneData) return 0;
    auto md = dynamic_cast<BSGeometryMeshData*>(geom->GetGeomData());
    if (!md) return 0;

    const float havokScale = 69.969f;
    size_t nb = boneData->boneXforms.size();
    std::vector<std::vector<Vector3>> pts(nb);
    size_t nv = std::min(md->skinWeights.size(), md->vertices.size());
    for (size_t vi = 0; vi < nv; vi++) {
        Vector3 vm = md->vertices[vi] / havokScale;   // game units -> metric (bind space)
        for (const auto& bw : md->skinWeights[vi]) {
            if (bw.weight == 0 || bw.boneIndex >= nb) continue;
            pts[bw.boneIndex].push_back(
                boneData->boneXforms[bw.boneIndex].boneTransform.ApplyTransform(vm));
        }
    }
    for (size_t b = 0; b < nb; b++) {
        if (!pts[b].empty())
            boneData->boneXforms[b].bounds = BoundingSphere(pts[b]);
    }
    return 1;
    NIFLY_GUARD_END(0)
}

