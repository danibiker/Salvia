/* GENERADO por gend3d9proxy.pl: no editar a mano (ver d3d9proxy.txt).
 *
 * Cada funcion de Direct3D que usa un core en DLL salta a la de Salvia por
 * g_d3d9proxy, que Salvia rellena con salvia_set_d3d9_table al cargar la DLL. */
#include <xtl.h>
#include <d3dx9.h>
#include <xgraphics.h>
#include <d3d9proxy_list.h>

extern "C" {

static void *g_d3d9proxy[D3DPX_COUNT];

/* Ordinal 101 (CORE_ORD_SALVIA_D3D9_TABLE en coredll_abi.h).  0 si la tabla no
 * es la de esta lista. */
unsigned salvia_set_d3d9_table(void *const *table, unsigned count, unsigned hash)
{
	unsigned i;
	if (!table || count != D3DPX_COUNT || hash != D3DPX_HASH)
		return 0;
	for (i = 0; i < count; i++)
		g_d3d9proxy[i] = table[i];
	return count;
}

}

void WINAPI D3DArrayTexture_AsyncLockRect(D3DArrayTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT ArrayIndex, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DArrayTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT ArrayIndex, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DArrayTexture_AsyncLockRect])(pThis, AsyncBlock, ArrayIndex, Level, pLockedRect, pRect, Flags);
}

DWORD WINAPI D3DArrayTexture_GetArraySize(D3DArrayTexture *pThis)
{
	typedef DWORD (WINAPI *fn_t)(D3DArrayTexture *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DArrayTexture_GetArraySize])(pThis);
}

D3DSurface* WINAPI D3DArrayTexture_GetArraySurface(D3DArrayTexture *pThis, UINT ArrayIndex, UINT Level)
{
	typedef D3DSurface* (WINAPI *fn_t)(D3DArrayTexture *pThis, UINT ArrayIndex, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DArrayTexture_GetArraySurface])(pThis, ArrayIndex, Level);
}

void WINAPI D3DArrayTexture_GetLevelDesc(D3DArrayTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DArrayTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DArrayTexture_GetLevelDesc])(pThis, Level, pDesc);
}

void WINAPI D3DArrayTexture_LockRect(D3DArrayTexture *pThis, UINT ArrayIndex, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DArrayTexture *pThis, UINT ArrayIndex, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DArrayTexture_LockRect])(pThis, ArrayIndex, Level, pLockedRect, pRect, Flags);
}

void WINAPI D3DArrayTexture_UnlockRect(D3DArrayTexture *pThis, UINT ArrayIndex, UINT Level)
{
	typedef void (WINAPI *fn_t)(D3DArrayTexture *pThis, UINT ArrayIndex, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DArrayTexture_UnlockRect])(pThis, ArrayIndex, Level);
}

void WINAPI D3DAsyncCommandBufferCall_FixupAndSignalEx(D3DAsyncCommandBufferCall* pAsyncCommandBufferCall, D3DCommandBuffer** ppUserCommandBuffers, DWORD* pPredicationSelects, DWORD CommandBufferCount, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DAsyncCommandBufferCall* pAsyncCommandBufferCall, D3DCommandBuffer** ppUserCommandBuffers, DWORD* pPredicationSelects, DWORD CommandBufferCount, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DAsyncCommandBufferCall_FixupAndSignalEx])(pAsyncCommandBufferCall, ppUserCommandBuffers, pPredicationSelects, CommandBufferCount, Flags);
}

HRESULT WINAPI D3DAsyncCommandBufferCall_Reset(D3DAsyncCommandBufferCall* pD3DCall, D3DTAGCOLLECTION* pInheritTags, D3DTAGCOLLECTION* pPersistTags, DWORD NumSegments, DWORD Flags)
{
	typedef HRESULT (WINAPI *fn_t)(D3DAsyncCommandBufferCall* pD3DCall, D3DTAGCOLLECTION* pInheritTags, D3DTAGCOLLECTION* pPersistTags, DWORD NumSegments, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DAsyncCommandBufferCall_Reset])(pD3DCall, pInheritTags, pPersistTags, NumSegments, Flags);
}

void WINAPI D3DBaseTexture_AsyncLockTail(D3DBaseTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT ArrayIndex, D3DLOCKED_TAIL *pLockedTail, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DBaseTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT ArrayIndex, D3DLOCKED_TAIL *pLockedTail, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DBaseTexture_AsyncLockTail])(pThis, AsyncBlock, ArrayIndex, pLockedTail, Flags);
}

DWORD WINAPI D3DBaseTexture_GetLevelCount(D3DBaseTexture *pThis)
{
	typedef DWORD (WINAPI *fn_t)(D3DBaseTexture *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DBaseTexture_GetLevelCount])(pThis);
}

void WINAPI D3DBaseTexture_GetTailDesc(D3DBaseTexture *pThis, D3DMIPTAIL_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DBaseTexture *pThis, D3DMIPTAIL_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DBaseTexture_GetTailDesc])(pThis, pDesc);
}

void WINAPI D3DBaseTexture_LockTail(D3DBaseTexture *pThis, UINT ArrayIndex, D3DLOCKED_TAIL *pLockedTail, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DBaseTexture *pThis, UINT ArrayIndex, D3DLOCKED_TAIL *pLockedTail, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DBaseTexture_LockTail])(pThis, ArrayIndex, pLockedTail, Flags);
}

void WINAPI D3DBaseTexture_UnlockTail(D3DBaseTexture *pThis, UINT ArrayIndex)
{
	typedef void (WINAPI *fn_t)(D3DBaseTexture *pThis, UINT ArrayIndex);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DBaseTexture_UnlockTail])(pThis, ArrayIndex);
}

void WINAPI D3DCommandBuffer_BeginDynamicFixups(D3DCommandBuffer *pThis)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_BeginDynamicFixups])(pThis);
}

void WINAPI D3DCommandBuffer_BeginFixupCreation(D3DCommandBuffer *pThis)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_BeginFixupCreation])(pThis);
}

void WINAPI D3DCommandBuffer_BeginReconstruction(D3DCommandBuffer *pThis, DWORD Flags, void* pPhysicalPart, void* pInitializationPart)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, void* pPhysicalPart, void* pInitializationPart);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_BeginReconstruction])(pThis, Flags, pPhysicalPart, pInitializationPart);
}

DWORD WINAPI D3DCommandBuffer_CreateClipRectFixup(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateClipRectFixup])(pThis, Flags, StartMarker, StopMarker);
}

D3DCommandBuffer* WINAPI D3DCommandBuffer_CreateClone(D3DCommandBuffer *pThis, DWORD Flags)
{
	typedef D3DCommandBuffer* (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateClone])(pThis, Flags);
}

DWORD WINAPI D3DCommandBuffer_CreateCommandBufferFixup(D3DCommandBuffer *pThis, DWORD Flags, D3DCommandBuffer* pCommandBuffer, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DCommandBuffer* pCommandBuffer, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateCommandBufferFixup])(pThis, Flags, pCommandBuffer, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateConstantBufferFixup(D3DCommandBuffer *pThis, DWORD Flags, D3DConstantBuffer* pConstantBuffer, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DConstantBuffer* pConstantBuffer, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateConstantBufferFixup])(pThis, Flags, pConstantBuffer, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateIndexBufferFixup(D3DCommandBuffer *pThis, DWORD Flags, D3DIndexBuffer* pIndexBuffer, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DIndexBuffer* pIndexBuffer, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateIndexBufferFixup])(pThis, Flags, pIndexBuffer, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreatePixelShaderConstantFFixup(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartRegister, DWORD Vector4fCount, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartRegister, DWORD Vector4fCount, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreatePixelShaderConstantFFixup])(pThis, Flags, StartRegister, Vector4fCount, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreatePixelShaderFixup(D3DCommandBuffer *pThis, DWORD Flags, D3DPixelShader* pPixelShader, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DPixelShader* pPixelShader, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreatePixelShaderFixup])(pThis, Flags, pPixelShader, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateSurfacesFixup(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateSurfacesFixup])(pThis, Flags, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateTextureFixup(D3DCommandBuffer *pThis, DWORD Flags, D3DBaseTexture* pTexture, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DBaseTexture* pTexture, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateTextureFixup])(pThis, Flags, pTexture, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateVertexBufferFixup(D3DCommandBuffer *pThis, DWORD Flags, D3DVertexBuffer* pVertexBuffer, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DVertexBuffer* pVertexBuffer, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateVertexBufferFixup])(pThis, Flags, pVertexBuffer, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateVertexShaderConstantFFixup(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartRegister, DWORD Vector4fCount, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartRegister, DWORD Vector4fCount, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateVertexShaderConstantFFixup])(pThis, Flags, StartRegister, Vector4fCount, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateVertexShaderFixup(D3DCommandBuffer *pThis, DWORD Flags, D3DVertexShader* pVertexShader, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DVertexShader* pVertexShader, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateVertexShaderFixup])(pThis, Flags, pVertexShader, StartMarker, StopMarker);
}

DWORD WINAPI D3DCommandBuffer_CreateViewportFixup(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartMarker, DWORD StopMarker)
{
	typedef DWORD (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, DWORD StartMarker, DWORD StopMarker);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_CreateViewportFixup])(pThis, Flags, StartMarker, StopMarker);
}

HRESULT WINAPI D3DCommandBuffer_Deconstruct(D3DCommandBuffer *pThis, DWORD Flags, D3DCommandBuffer* pHeaderPart, DWORD* pHeaderSize, void* pPhysicalPart, DWORD* pPhysicalSize, void* pInitializationPart, DWORD* pInitializationSize)
{
	typedef HRESULT (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DCommandBuffer* pHeaderPart, DWORD* pHeaderSize, void* pPhysicalPart, DWORD* pPhysicalSize, void* pInitializationPart, DWORD* pInitializationSize);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_Deconstruct])(pThis, Flags, pHeaderPart, pHeaderSize, pPhysicalPart, pPhysicalSize, pInitializationPart, pInitializationSize);
}

void WINAPI D3DCommandBuffer_EndDynamicFixups(D3DCommandBuffer *pThis)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_EndDynamicFixups])(pThis);
}

HRESULT WINAPI D3DCommandBuffer_EndFixupCreation(D3DCommandBuffer *pThis)
{
	typedef HRESULT (WINAPI *fn_t)(D3DCommandBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_EndFixupCreation])(pThis);
}

void WINAPI D3DCommandBuffer_EndReconstruction(D3DCommandBuffer *pThis)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_EndReconstruction])(pThis);
}

void WINAPI D3DCommandBuffer_GetClone(D3DCommandBuffer *pThis, DWORD Flags, D3DCommandBuffer* pHeaderPart, DWORD* pHeaderSize, void* pPhysicalPart, DWORD* pPhysicalSize)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DCommandBuffer* pHeaderPart, DWORD* pHeaderSize, void* pPhysicalPart, DWORD* pPhysicalSize);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_GetClone])(pThis, Flags, pHeaderPart, pHeaderSize, pPhysicalPart, pPhysicalSize);
}

void WINAPI D3DCommandBuffer_GetResources(D3DCommandBuffer *pThis, DWORD Flags, D3DResource** ppResourceList, DWORD* pBufferSize)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD Flags, D3DResource** ppResourceList, DWORD* pBufferSize);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_GetResources])(pThis, Flags, ppResourceList, pBufferSize);
}

void WINAPI D3DCommandBuffer_SetClipRect(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST RECT* pRect)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST RECT* pRect);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetClipRect])(pThis, FixupHandle, pRect);
}

void WINAPI D3DCommandBuffer_SetCommandBuffer(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DCommandBuffer* pCommandBuffer)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DCommandBuffer* pCommandBuffer);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetCommandBuffer])(pThis, FixupHandle, pCommandBuffer);
}

void WINAPI D3DCommandBuffer_SetConstantBuffer(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DConstantBuffer* pConstantBuffer)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DConstantBuffer* pConstantBuffer);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetConstantBuffer])(pThis, FixupHandle, pConstantBuffer);
}

void WINAPI D3DCommandBuffer_SetIndexBuffer(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DIndexBuffer* pIndexBuffer)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DIndexBuffer* pIndexBuffer);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetIndexBuffer])(pThis, FixupHandle, pIndexBuffer);
}

void WINAPI D3DCommandBuffer_SetPixelShader(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DPixelShader* pPixelShader)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DPixelShader* pPixelShader);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetPixelShader])(pThis, FixupHandle, pPixelShader);
}

void WINAPI D3DCommandBuffer_SetPixelShaderConstantF(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST float* pConstantData)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST float* pConstantData);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetPixelShaderConstantF])(pThis, FixupHandle, pConstantData);
}

void WINAPI D3DCommandBuffer_SetSurfaces(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST D3DSURFACES* pSurfaces)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST D3DSURFACES* pSurfaces);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetSurfaces])(pThis, FixupHandle, pSurfaces);
}

void WINAPI D3DCommandBuffer_SetTexture(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DBaseTexture* pTexture)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DBaseTexture* pTexture);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetTexture])(pThis, FixupHandle, pTexture);
}

void WINAPI D3DCommandBuffer_SetVertexBuffer(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DVertexBuffer* pVertexBuffer)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DVertexBuffer* pVertexBuffer);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetVertexBuffer])(pThis, FixupHandle, pVertexBuffer);
}

void WINAPI D3DCommandBuffer_SetVertexShader(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DVertexShader* pVertexShader)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, D3DVertexShader* pVertexShader);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetVertexShader])(pThis, FixupHandle, pVertexShader);
}

void WINAPI D3DCommandBuffer_SetVertexShaderConstantF(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST float* pConstantData)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST float* pConstantData);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetVertexShaderConstantF])(pThis, FixupHandle, pConstantData);
}

void WINAPI D3DCommandBuffer_SetViewport(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST D3DVIEWPORT9* pViewport)
{
	typedef void (WINAPI *fn_t)(D3DCommandBuffer *pThis, DWORD FixupHandle, CONST D3DVIEWPORT9* pViewport);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCommandBuffer_SetViewport])(pThis, FixupHandle, pViewport);
}

D3DVECTOR4* WINAPI D3DConstantBuffer_AsyncLock(D3DConstantBuffer *pThis, D3DASYNCBLOCK AsyncBlock, DWORD Flags)
{
	typedef D3DVECTOR4* (WINAPI *fn_t)(D3DConstantBuffer *pThis, D3DASYNCBLOCK AsyncBlock, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DConstantBuffer_AsyncLock])(pThis, AsyncBlock, Flags);
}

D3DVECTOR4* WINAPI D3DConstantBuffer_Lock(D3DConstantBuffer *pThis, DWORD Flags)
{
	typedef D3DVECTOR4* (WINAPI *fn_t)(D3DConstantBuffer *pThis, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DConstantBuffer_Lock])(pThis, Flags);
}

void WINAPI D3DConstantBuffer_Unlock(D3DConstantBuffer *pThis)
{
	typedef void (WINAPI *fn_t)(D3DConstantBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DConstantBuffer_Unlock])(pThis);
}

void WINAPI D3DCubeTexture_AsyncLockRect(D3DCubeTexture *pThis, D3DASYNCBLOCK AsyncBlock, D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DCubeTexture *pThis, D3DASYNCBLOCK AsyncBlock, D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCubeTexture_AsyncLockRect])(pThis, AsyncBlock, FaceType, Level, pLockedRect, pRect, Flags);
}

D3DSurface* WINAPI D3DCubeTexture_GetCubeMapSurface(D3DCubeTexture *pThis, D3DCUBEMAP_FACES FaceType, UINT Level)
{
	typedef D3DSurface* (WINAPI *fn_t)(D3DCubeTexture *pThis, D3DCUBEMAP_FACES FaceType, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCubeTexture_GetCubeMapSurface])(pThis, FaceType, Level);
}

void WINAPI D3DCubeTexture_GetLevelDesc(D3DCubeTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DCubeTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCubeTexture_GetLevelDesc])(pThis, Level, pDesc);
}

void WINAPI D3DCubeTexture_LockRect(D3DCubeTexture *pThis, D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DCubeTexture *pThis, D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCubeTexture_LockRect])(pThis, FaceType, Level, pLockedRect, pRect, Flags);
}

void WINAPI D3DCubeTexture_UnlockRect(D3DCubeTexture *pThis, D3DCUBEMAP_FACES FaceType, UINT Level)
{
	typedef void (WINAPI *fn_t)(D3DCubeTexture *pThis, D3DCUBEMAP_FACES FaceType, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DCubeTexture_UnlockRect])(pThis, FaceType, Level);
}

void WINAPI D3DDevice_AcquireThreadOwnership(D3DDevice* pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_AcquireThreadOwnership])(pDevice);
}

ULONG WINAPI D3DDevice_AddRef(D3DDevice *pDevice)
{
	typedef ULONG (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_AddRef])(pDevice);
}

void WINAPI D3DDevice_BeginCommandBuffer(D3DDevice* pDevice, D3DCommandBuffer* pCommandBuffer, DWORD Flags, CONST D3DTAGCOLLECTION* pInheritTags, CONST D3DTAGCOLLECTION* pPersistTags, CONST D3DRECT* pTilingRects, DWORD TileCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DCommandBuffer* pCommandBuffer, DWORD Flags, CONST D3DTAGCOLLECTION* pInheritTags, CONST D3DTAGCOLLECTION* pPersistTags, CONST D3DRECT* pTilingRects, DWORD TileCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginCommandBuffer])(pDevice, pCommandBuffer, Flags, pInheritTags, pPersistTags, pTilingRects, TileCount);
}

void WINAPI D3DDevice_BeginConditionalRendering(D3DDevice* pDevice, DWORD Identifier)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Identifier);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginConditionalRendering])(pDevice, Identifier);
}

void WINAPI D3DDevice_BeginConditionalSurvey(D3DDevice* pDevice, DWORD Identifier, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Identifier, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginConditionalSurvey])(pDevice, Identifier, Flags);
}

void WINAPI D3DDevice_BeginExport(D3DDevice* pDevice, DWORD Index, D3DResource* pResource, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Index, D3DResource* pResource, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginExport])(pDevice, Index, pResource, Flags);
}

HRESULT WINAPI D3DDevice_BeginIndexedVertices(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT NumVertices, UINT IndexCount, D3DFORMAT IndexDataFormat, UINT VertexStreamZeroStride, void** ppIndexData, void** ppVertexData)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT NumVertices, UINT IndexCount, D3DFORMAT IndexDataFormat, UINT VertexStreamZeroStride, void** ppIndexData, void** ppVertexData);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginIndexedVertices])(pDevice, PrimitiveType, BaseVertexIndex, NumVertices, IndexCount, IndexDataFormat, VertexStreamZeroStride, ppIndexData, ppVertexData);
}

HRESULT WINAPI D3DDevice_BeginShaderConstantF4(D3DDevice *pDevice, BOOL PixelShader, UINT StartRegister, D3DVECTOR4** ppCachedConstantData, D3DVECTOR4** ppWriteCombinedConstantData, DWORD Vector4fCount)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice *pDevice, BOOL PixelShader, UINT StartRegister, D3DVECTOR4** ppCachedConstantData, D3DVECTOR4** ppWriteCombinedConstantData, DWORD Vector4fCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginShaderConstantF4])(pDevice, PixelShader, StartRegister, ppCachedConstantData, ppWriteCombinedConstantData, Vector4fCount);
}

void WINAPI D3DDevice_BeginTiling(D3DDevice* pDevice, DWORD Flags, DWORD Count, CONST D3DRECT* pTileRects, CONST D3DVECTOR4* pClearColor, float ClearZ, DWORD ClearStencil)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags, DWORD Count, CONST D3DRECT* pTileRects, CONST D3DVECTOR4* pClearColor, float ClearZ, DWORD ClearStencil);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginTiling])(pDevice, Flags, Count, pTileRects, pClearColor, ClearZ, ClearStencil);
}

void* WINAPI D3DDevice_BeginVertices(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT VertexCount, UINT VertexStreamZeroStride)
{
	typedef void* (WINAPI *fn_t)(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT VertexCount, UINT VertexStreamZeroStride);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginVertices])(pDevice, PrimitiveType, VertexCount, VertexStreamZeroStride);
}

HANDLE WINAPI D3DDevice_BeginVisibilitySurvey(D3DDevice* pDevice, DWORD Flags)
{
	typedef HANDLE (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginVisibilitySurvey])(pDevice, Flags);
}

void WINAPI D3DDevice_BeginZPass(D3DDevice* pDevice, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BeginZPass])(pDevice, Flags);
}

void WINAPI D3DDevice_BlockOnFence(DWORD Fence)
{
	typedef void (WINAPI *fn_t)(DWORD Fence);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BlockOnFence])(Fence);
}

void WINAPI D3DDevice_BlockUntilIdle(D3DDevice *pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_BlockUntilIdle])(pDevice);
}

void WINAPI D3DDevice_Clear(D3DDevice *pDevice, DWORD Count, CONST D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil, BOOL EDRAMClear)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD Count, CONST D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil, BOOL EDRAMClear);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Clear])(pDevice, Count, pRects, Flags, Color, Z, Stencil, EDRAMClear);
}

void WINAPI D3DDevice_ClearF(D3DDevice *pDevice, DWORD Flags, CONST D3DRECT *pRect, CONST D3DVECTOR4* pColor, float Z, DWORD Stencil)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD Flags, CONST D3DRECT *pRect, CONST D3DVECTOR4* pColor, float Z, DWORD Stencil);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_ClearF])(pDevice, Flags, pRect, pColor, Z, Stencil);
}

D3DAsyncCommandBufferCall* WINAPI D3DDevice_CreateAsyncCommandBufferCall(D3DDevice* pDevice, D3DTAGCOLLECTION* pInheritTags, D3DTAGCOLLECTION* pPersistTags, DWORD NumSegments, DWORD Flags)
{
	typedef D3DAsyncCommandBufferCall* (WINAPI *fn_t)(D3DDevice* pDevice, D3DTAGCOLLECTION* pInheritTags, D3DTAGCOLLECTION* pPersistTags, DWORD NumSegments, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateAsyncCommandBufferCall])(pDevice, pInheritTags, pPersistTags, NumSegments, Flags);
}

D3DCommandBuffer* WINAPI D3DDevice_CreateCommandBuffer(UINT Size, DWORD Flags)
{
	typedef D3DCommandBuffer* (WINAPI *fn_t)(UINT Size, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateCommandBuffer])(Size, Flags);
}

D3DConstantBuffer* WINAPI D3DDevice_CreateConstantBuffer(UINT VectorCount, DWORD Usage)
{
	typedef D3DConstantBuffer* (WINAPI *fn_t)(UINT VectorCount, DWORD Usage);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateConstantBuffer])(VectorCount, Usage);
}

D3DCommandBuffer* WINAPI D3DDevice_CreateGrowableCommandBuffer(DWORD Flags, D3DALLOCATECALLBACK pAllocateCallback, D3DFREECALLBACK pFreeCallback, D3DQUERYCALLBACK pQueryCallback, DWORD CallbackContext, DWORD SegmentSize)
{
	typedef D3DCommandBuffer* (WINAPI *fn_t)(DWORD Flags, D3DALLOCATECALLBACK pAllocateCallback, D3DFREECALLBACK pFreeCallback, D3DQUERYCALLBACK pQueryCallback, DWORD CallbackContext, DWORD SegmentSize);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateGrowableCommandBuffer])(Flags, pAllocateCallback, pFreeCallback, pQueryCallback, CallbackContext, SegmentSize);
}

D3DIndexBuffer* WINAPI D3DDevice_CreateIndexBuffer(UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL UnusedPool)
{
	typedef D3DIndexBuffer* (WINAPI *fn_t)(UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL UnusedPool);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateIndexBuffer])(Length, Usage, Format, UnusedPool);
}

D3DOcclusionQueryBatch* WINAPI D3DDevice_CreateOcclusionQueryBatch(D3DDevice* pDevice, UINT NumSlots, UINT NumTiles)
{
	typedef D3DOcclusionQueryBatch* (WINAPI *fn_t)(D3DDevice* pDevice, UINT NumSlots, UINT NumTiles);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateOcclusionQueryBatch])(pDevice, NumSlots, NumTiles);
}

D3DPixelShader* WINAPI D3DDevice_CreatePixelShader(CONST DWORD *pFunction)
{
	typedef D3DPixelShader* (WINAPI *fn_t)(CONST DWORD *pFunction);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreatePixelShader])(pFunction);
}

D3DQuery* WINAPI D3DDevice_CreateQuery(D3DDevice *pDevice, D3DQUERYTYPE Type)
{
	typedef D3DQuery* (WINAPI *fn_t)(D3DDevice *pDevice, D3DQUERYTYPE Type);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateQuery])(pDevice, Type);
}

D3DQuery* WINAPI D3DDevice_CreateQueryTiled(D3DDevice *pDevice, D3DQUERYTYPE Type, DWORD TileCount)
{
	typedef D3DQuery* (WINAPI *fn_t)(D3DDevice *pDevice, D3DQUERYTYPE Type, DWORD TileCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateQueryTiled])(pDevice, Type, TileCount);
}

D3DStateBlock* WINAPI D3DDevice_CreateStateBlock(D3DDevice* pDevice, D3DSTATEBLOCKTYPE Type)
{
	typedef D3DStateBlock* (WINAPI *fn_t)(D3DDevice* pDevice, D3DSTATEBLOCKTYPE Type);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateStateBlock])(pDevice, Type);
}

D3DSurface* WINAPI D3DDevice_CreateSurface(DWORD Width, DWORD Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, CONST D3DSURFACE_PARAMETERS* pParameters)
{
	typedef D3DSurface* (WINAPI *fn_t)(DWORD Width, DWORD Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, CONST D3DSURFACE_PARAMETERS* pParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateSurface])(Width, Height, Format, MultiSample, pParameters);
}

D3DBaseTexture* WINAPI D3DDevice_CreateTexture(DWORD Width, DWORD Height, DWORD Depth, DWORD Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL UnusedPool, D3DRESOURCETYPE D3DType)
{
	typedef D3DBaseTexture* (WINAPI *fn_t)(DWORD Width, DWORD Height, DWORD Depth, DWORD Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL UnusedPool, D3DRESOURCETYPE D3DType);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateTexture])(Width, Height, Depth, Levels, Usage, Format, UnusedPool, D3DType);
}

D3DVertexBuffer* WINAPI D3DDevice_CreateVertexBuffer(UINT Length, DWORD Usage, D3DPOOL UnusedPool)
{
	typedef D3DVertexBuffer* (WINAPI *fn_t)(UINT Length, DWORD Usage, D3DPOOL UnusedPool);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateVertexBuffer])(Length, Usage, UnusedPool);
}

D3DVertexDeclaration* WINAPI D3DDevice_CreateVertexDeclaration(CONST D3DVERTEXELEMENT9* pVertexElements)
{
	typedef D3DVertexDeclaration* (WINAPI *fn_t)(CONST D3DVERTEXELEMENT9* pVertexElements);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateVertexDeclaration])(pVertexElements);
}

D3DVertexShader* WINAPI D3DDevice_CreateVertexShader(CONST DWORD *pFunction)
{
	typedef D3DVertexShader* (WINAPI *fn_t)(CONST DWORD *pFunction);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_CreateVertexShader])(pFunction);
}

void WINAPI D3DDevice_DrawIndexedTessellatedVertices(D3DDevice *pDevice, D3DTESSPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT StartIndex, UINT IndexCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DTESSPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT StartIndex, UINT IndexCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_DrawIndexedTessellatedVertices])(pDevice, PrimitiveType, BaseVertexIndex, StartIndex, IndexCount);
}

void WINAPI D3DDevice_DrawIndexedVertices(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT StartIndex, UINT IndexCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT StartIndex, UINT IndexCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_DrawIndexedVertices])(pDevice, PrimitiveType, BaseVertexIndex, StartIndex, IndexCount);
}

void WINAPI D3DDevice_DrawIndexedVerticesUP(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT MinVertexIndex, UINT NumVertices, UINT IndexCount, CONST void *pIndexData, D3DFORMAT IndexDataFormat, CONST void *pVertexStreamZeroData, UINT VertexStreamZeroStride)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT MinVertexIndex, UINT NumVertices, UINT IndexCount, CONST void *pIndexData, D3DFORMAT IndexDataFormat, CONST void *pVertexStreamZeroData, UINT VertexStreamZeroStride);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_DrawIndexedVerticesUP])(pDevice, PrimitiveType, MinVertexIndex, NumVertices, IndexCount, pIndexData, IndexDataFormat, pVertexStreamZeroData, VertexStreamZeroStride);
}

void WINAPI D3DDevice_DrawTessellatedVertices(D3DDevice *pDevice, D3DTESSPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT VertexCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DTESSPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT VertexCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_DrawTessellatedVertices])(pDevice, PrimitiveType, StartVertex, VertexCount);
}

void WINAPI D3DDevice_DrawVertices(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT VertexCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT VertexCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_DrawVertices])(pDevice, PrimitiveType, StartVertex, VertexCount);
}

void WINAPI D3DDevice_DrawVerticesUP(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT VertexCount, CONST void *pVertexStreamZeroData, UINT VertexStreamZeroStride)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DPRIMITIVETYPE PrimitiveType, UINT VertexCount, CONST void *pVertexStreamZeroData, UINT VertexStreamZeroStride);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_DrawVerticesUP])(pDevice, PrimitiveType, VertexCount, pVertexStreamZeroData, VertexStreamZeroStride);
}

HRESULT WINAPI D3DDevice_EndCommandBuffer(D3DDevice* pDevice)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndCommandBuffer])(pDevice);
}

void WINAPI D3DDevice_EndConditionalRendering(D3DDevice* pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndConditionalRendering])(pDevice);
}

void WINAPI D3DDevice_EndConditionalSurvey(D3DDevice* pDevice, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndConditionalSurvey])(pDevice, Flags);
}

void WINAPI D3DDevice_EndExport(D3DDevice* pDevice, DWORD Index, D3DResource* pResource, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Index, D3DResource* pResource, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndExport])(pDevice, Index, pResource, Flags);
}

void WINAPI D3DDevice_EndIndexedVertices(D3DDevice *pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndIndexedVertices])(pDevice);
}

HRESULT WINAPI D3DDevice_EndTiling(D3DDevice* pDevice, DWORD ResolveFlags, CONST D3DRECT* pResolveRects, D3DBaseTexture* pDestTexture, CONST D3DVECTOR4* pClearColor, float ClearZ, DWORD ClearStencil, CONST D3DRESOLVE_PARAMETERS* pParameters)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice, DWORD ResolveFlags, CONST D3DRECT* pResolveRects, D3DBaseTexture* pDestTexture, CONST D3DVECTOR4* pClearColor, float ClearZ, DWORD ClearStencil, CONST D3DRESOLVE_PARAMETERS* pParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndTiling])(pDevice, ResolveFlags, pResolveRects, pDestTexture, pClearColor, ClearZ, ClearStencil, pParameters);
}

void WINAPI D3DDevice_EndVertices(D3DDevice *pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndVertices])(pDevice);
}

void WINAPI D3DDevice_EndVisibilitySurvey(D3DDevice* pDevice, HANDLE VisibilityHandle)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, HANDLE VisibilityHandle);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndVisibilitySurvey])(pDevice, VisibilityHandle);
}

HRESULT WINAPI D3DDevice_EndZPass(D3DDevice* pDevice)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_EndZPass])(pDevice);
}

void WINAPI D3DDevice_FlushHiZStencil(D3DDevice* pDevice, D3DFHZS_FLUSHTYPE FlushType)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DFHZS_FLUSHTYPE FlushType);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_FlushHiZStencil])(pDevice, FlushType);
}

D3DSurface* WINAPI D3DDevice_GetBackBuffer(D3DDevice *pDevice)
{
	typedef D3DSurface* (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetBackBuffer])(pDevice);
}

void WINAPI D3DDevice_GetBlendState(D3DDevice* pDevice, DWORD RenderTargetIndex, D3DBLENDSTATE* pBlendState)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD RenderTargetIndex, D3DBLENDSTATE* pBlendState);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetBlendState])(pDevice, RenderTargetIndex, pBlendState);
}

void WINAPI D3DDevice_GetClipPlane(D3DDevice *pDevice, DWORD Index, float* pPlane)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD Index, float* pPlane);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetClipPlane])(pDevice, Index, pPlane);
}

float WINAPI D3DDevice_GetCounter(D3DDevice* pDevice, D3DCOUNTER CounterID)
{
	typedef float (WINAPI *fn_t)(D3DDevice* pDevice, D3DCOUNTER CounterID);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetCounter])(pDevice, CounterID);
}

void WINAPI D3DDevice_GetCreationParameters(D3DDevice *pDevice, D3DDEVICE_CREATION_PARAMETERS *pParameters)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DDEVICE_CREATION_PARAMETERS *pParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetCreationParameters])(pDevice, pParameters);
}

DWORD WINAPI D3DDevice_GetCurrentFence(void)
{
	typedef DWORD (WINAPI *fn_t)(void);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetCurrentFence])();
}

D3DSurface* WINAPI D3DDevice_GetDepthStencilSurface(D3DDevice *pDevice)
{
	typedef D3DSurface* (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetDepthStencilSurface])(pDevice);
}

void WINAPI D3DDevice_GetDeviceCaps(D3DDevice *pDevice, D3DCAPS9 *pCaps)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DCAPS9 *pCaps);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetDeviceCaps])(pDevice, pCaps);
}

DWORD WINAPI D3DDevice_GetDeviceState(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetDeviceState])(pDevice);
}

void WINAPI D3DDevice_GetDirect3D(D3DDevice *pDevice, Direct3D **ppD3D9)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, Direct3D **ppD3D9);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetDirect3D])(pDevice, ppD3D9);
}

void WINAPI D3DDevice_GetDisplayMode(D3DDevice *pDevice, UINT UnusedSwapChain, D3DDISPLAYMODE *pMode)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT UnusedSwapChain, D3DDISPLAYMODE *pMode);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetDisplayMode])(pDevice, UnusedSwapChain, pMode);
}

DWORD WINAPI D3DDevice_GetFVF(D3DDevice *pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetFVF])(pDevice);
}

D3DTexture* WINAPI D3DDevice_GetFrontBuffer(D3DDevice *pDevice)
{
	typedef D3DTexture* (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetFrontBuffer])(pDevice);
}

void WINAPI D3DDevice_GetGammaRamp(D3DDevice *pDevice, D3DGAMMARAMP *pRamp)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DGAMMARAMP *pRamp);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetGammaRamp])(pDevice, pRamp);
}

D3DIndexBuffer* WINAPI D3DDevice_GetIndices(D3DDevice *pDevice)
{
	typedef D3DIndexBuffer* (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetIndices])(pDevice);
}

DWORD WINAPI D3DDevice_GetNumPasses(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetNumPasses])(pDevice);
}

void WINAPI D3DDevice_GetPWLGamma(D3DDevice *pDevice, D3DPWLGAMMA *pRamp)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DPWLGAMMA *pRamp);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetPWLGamma])(pDevice, pRamp);
}

HRESULT WINAPI D3DDevice_GetPersistedTexture(D3DDevice* pDevice, D3DTexture** pFrontBuffer)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice, D3DTexture** pFrontBuffer);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetPersistedTexture])(pDevice, pFrontBuffer);
}

void WINAPI D3DDevice_GetPixelShader(D3DDevice *pDevice, D3DPixelShader** ppShader)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DPixelShader** ppShader);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetPixelShader])(pDevice, ppShader);
}

void WINAPI D3DDevice_GetPixelShaderConstantB(D3DDevice *pDevice, UINT StartRegister, BOOL *pConstantData, DWORD BoolCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, BOOL *pConstantData, DWORD BoolCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetPixelShaderConstantB])(pDevice, StartRegister, pConstantData, BoolCount);
}

void WINAPI D3DDevice_GetPixelShaderConstantF(D3DDevice *pDevice, UINT StartRegister, float *pConstantData, DWORD Vector4fCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, float *pConstantData, DWORD Vector4fCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetPixelShaderConstantF])(pDevice, StartRegister, pConstantData, Vector4fCount);
}

void WINAPI D3DDevice_GetPixelShaderConstantI(D3DDevice *pDevice, UINT StartRegister, int *pConstantData, DWORD Vector4iCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, int *pConstantData, DWORD Vector4iCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetPixelShaderConstantI])(pDevice, StartRegister, pConstantData, Vector4iCount);
}

void WINAPI D3DDevice_GetRasterStatus(D3DDevice *pDevice, D3DRASTER_STATUS *pRasterStatus)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DRASTER_STATUS *pRasterStatus);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRasterStatus])(pDevice, pRasterStatus);
}

DWORD WINAPI D3DDevice_GetRenderState_AlphaBlendEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_AlphaBlendEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_AlphaFunc(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_AlphaFunc])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_AlphaRef(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_AlphaRef])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_AlphaTestEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_AlphaTestEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_AlphaToMaskEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_AlphaToMaskEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_AlphaToMaskOffsets(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_AlphaToMaskOffsets])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_BlendFactor(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_BlendFactor])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_BlendOp(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_BlendOp])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_BlendOpAlpha(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_BlendOpAlpha])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Buffer2Frames(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Buffer2Frames])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CCWStencilFail(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CCWStencilFail])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CCWStencilFunc(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CCWStencilFunc])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CCWStencilMask(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CCWStencilMask])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CCWStencilPass(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CCWStencilPass])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CCWStencilRef(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CCWStencilRef])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CCWStencilWriteMask(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CCWStencilWriteMask])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CCWStencilZFail(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CCWStencilZFail])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ClipPlaneEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ClipPlaneEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ColorWriteEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ColorWriteEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ColorWriteEnable1(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ColorWriteEnable1])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ColorWriteEnable2(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ColorWriteEnable2])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ColorWriteEnable3(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ColorWriteEnable3])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_CullMode(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_CullMode])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_DepthBias(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_DepthBias])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_DestBlend(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_DestBlend])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_DestBlendAlpha(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_DestBlendAlpha])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_DiscardBand_X(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_DiscardBand_X])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_DiscardBand_Y(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_DiscardBand_Y])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_FillMode(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_FillMode])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_GuardBand_X(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_GuardBand_X])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_GuardBand_Y(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_GuardBand_Y])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HalfPixelOffset(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HalfPixelOffset])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HiStencilEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HiStencilEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HiStencilFunc(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HiStencilFunc])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HiStencilRef(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HiStencilRef])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HiStencilWriteEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HiStencilWriteEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HiZEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HiZEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HiZWriteEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HiZWriteEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HighPrecisionBlendEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HighPrecisionBlendEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HighPrecisionBlendEnable1(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HighPrecisionBlendEnable1])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HighPrecisionBlendEnable2(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HighPrecisionBlendEnable2])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_HighPrecisionBlendEnable3(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_HighPrecisionBlendEnable3])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_LastPixel(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_LastPixel])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_LineWidth(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_LineWidth])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_MaxTessellationLevel(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_MaxTessellationLevel])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_MinTessellationLevel(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_MinTessellationLevel])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_MultiSampleAntiAlias(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_MultiSampleAntiAlias])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_MultiSampleMask(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_MultiSampleMask])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PointSize(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PointSize])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PointSizeMax(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PointSizeMax])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PointSizeMin(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PointSizeMin])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PointSpriteEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PointSpriteEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PresentImmediateThreshold(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PresentImmediateThreshold])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PresentInterval(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PresentInterval])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PrimitiveResetEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PrimitiveResetEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_PrimitiveResetIndex(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_PrimitiveResetIndex])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ScissorTestEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ScissorTestEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_SeparateAlphaBlendEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_SeparateAlphaBlendEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_SlopeScaleDepthBias(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_SlopeScaleDepthBias])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_SrcBlend(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_SrcBlend])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_SrcBlendAlpha(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_SrcBlendAlpha])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilFail(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilFail])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilFunc(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilFunc])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilMask(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilMask])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilPass(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilPass])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilRef(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilRef])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilWriteMask(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilWriteMask])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_StencilZFail(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_StencilZFail])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_TessellationMode(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_TessellationMode])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_TwoSidedStencilMode(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_TwoSidedStencilMode])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ViewportEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ViewportEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap0(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap0])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap1(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap1])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap10(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap10])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap11(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap11])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap12(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap12])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap13(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap13])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap14(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap14])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap15(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap15])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap2(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap2])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap3(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap3])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap4(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap4])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap5(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap5])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap6(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap6])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap7(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap7])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap8(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap8])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_Wrap9(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_Wrap9])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ZEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ZEnable])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ZFunc(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ZFunc])(pDevice);
}

DWORD WINAPI D3DDevice_GetRenderState_ZWriteEnable(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderState_ZWriteEnable])(pDevice);
}

D3DSurface* WINAPI D3DDevice_GetRenderTarget(D3DDevice *pDevice, DWORD RenderTargetIndex)
{
	typedef D3DSurface* (WINAPI *fn_t)(D3DDevice *pDevice, DWORD RenderTargetIndex);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetRenderTarget])(pDevice, RenderTargetIndex);
}

void WINAPI D3DDevice_GetSafeLevel(D3DDevice* pDevice, DWORD* pFlags, DWORD* pLevel)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD* pFlags, DWORD* pLevel);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSafeLevel])(pDevice, pFlags, pLevel);
}

DWORD WINAPI D3DDevice_GetSamplerState_AddressU(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_AddressU])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_AddressV(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_AddressV])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_AddressW(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_AddressW])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_AnisotropyBias(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_AnisotropyBias])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_BorderColor(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_BorderColor])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_HGradientExpBias(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_HGradientExpBias])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MagFilter(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MagFilter])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MagFilterZ(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MagFilterZ])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MaxAnisotropy(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MaxAnisotropy])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MaxMipLevel(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MaxMipLevel])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MinFilter(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MinFilter])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MinFilterZ(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MinFilterZ])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MinMipLevel(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MinMipLevel])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MipFilter(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MipFilter])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_MipMapLodBias(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_MipMapLodBias])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_PointBorderEnable(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_PointBorderEnable])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_SeparateZFilterEnable(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_SeparateZFilterEnable])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_TrilinearThreshold(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_TrilinearThreshold])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_VGradientExpBias(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_VGradientExpBias])(pDevice, Sampler);
}

DWORD WINAPI D3DDevice_GetSamplerState_WhiteBorderColorW(D3DDevice* pDevice, DWORD Sampler)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetSamplerState_WhiteBorderColorW])(pDevice, Sampler);
}

void WINAPI D3DDevice_GetScissorRect(D3DDevice* pDevice, RECT* pRect)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, RECT* pRect);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetScissorRect])(pDevice, pRect);
}

void WINAPI D3DDevice_GetScreenExtentQueryMode(D3DDevice* pDevice, D3DSCREENEXTENTQUERYMODE* pMode)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DSCREENEXTENTQUERYMODE* pMode);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetScreenExtentQueryMode])(pDevice, pMode);
}

void WINAPI D3DDevice_GetShaderGPRAllocation(D3DDevice* pDevice, DWORD* pFlags, DWORD* pVertexShaderCount, DWORD* pPixelShaderCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD* pFlags, DWORD* pVertexShaderCount, DWORD* pPixelShaderCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetShaderGPRAllocation])(pDevice, pFlags, pVertexShaderCount, pPixelShaderCount);
}

D3DVertexBuffer* WINAPI D3DDevice_GetStreamSource(D3DDevice *pDevice, UINT StreamNumber, UINT *pOffsetInBytes, UINT *pStride)
{
	typedef D3DVertexBuffer* (WINAPI *fn_t)(D3DDevice *pDevice, UINT StreamNumber, UINT *pOffsetInBytes, UINT *pStride);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetStreamSource])(pDevice, StreamNumber, pOffsetInBytes, pStride);
}

D3DBaseTexture* WINAPI D3DDevice_GetTexture(D3DDevice *pDevice, DWORD Sampler)
{
	typedef D3DBaseTexture* (WINAPI *fn_t)(D3DDevice *pDevice, DWORD Sampler);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetTexture])(pDevice, Sampler);
}

D3DVertexDeclaration* WINAPI D3DDevice_GetVertexDeclaration(D3DDevice *pDevice)
{
	typedef D3DVertexDeclaration* (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetVertexDeclaration])(pDevice);
}

void WINAPI D3DDevice_GetVertexShader(D3DDevice *pDevice, D3DVertexShader **ppShader)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DVertexShader **ppShader);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetVertexShader])(pDevice, ppShader);
}

void WINAPI D3DDevice_GetVertexShaderConstantB(D3DDevice *pDevice, UINT StartRegister, BOOL *pConstantData, DWORD BoolCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, BOOL *pConstantData, DWORD BoolCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetVertexShaderConstantB])(pDevice, StartRegister, pConstantData, BoolCount);
}

void WINAPI D3DDevice_GetVertexShaderConstantF(D3DDevice *pDevice, UINT StartRegister, float *pConstantData, DWORD Vector4fCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, float *pConstantData, DWORD Vector4fCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetVertexShaderConstantF])(pDevice, StartRegister, pConstantData, Vector4fCount);
}

void WINAPI D3DDevice_GetVertexShaderConstantI(D3DDevice *pDevice, UINT StartRegister, int *pConstantData, DWORD Vector4iCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, int *pConstantData, DWORD Vector4iCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetVertexShaderConstantI])(pDevice, StartRegister, pConstantData, Vector4iCount);
}

void WINAPI D3DDevice_GetViewport(D3DDevice *pDevice, D3DVIEWPORT9 *pViewport)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DVIEWPORT9 *pViewport);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetViewport])(pDevice, pViewport);
}

void WINAPI D3DDevice_GetViewportF(D3DDevice *pDevice, D3DVIEWPORTF9* pViewportF)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DVIEWPORTF9* pViewportF);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GetViewportF])(pDevice, pViewportF);
}

D3DVECTOR4* WINAPI D3DDevice_GpuBeginShaderConstantF4(D3DDevice* pDevice, BOOL PixelShader, UINT StartRegister, DWORD Vector4fCount)
{
	typedef D3DVECTOR4* (WINAPI *fn_t)(D3DDevice* pDevice, BOOL PixelShader, UINT StartRegister, DWORD Vector4fCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuBeginShaderConstantF4])(pDevice, PixelShader, StartRegister, Vector4fCount);
}

void WINAPI D3DDevice_GpuDisownAll(D3DDevice *pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuDisownAll])(pDevice);
}

void WINAPI D3DDevice_GpuLoadShaderConstantF4(D3DDevice* pDevice, BOOL PixelShader, UINT StartRegister, DWORD Vector4fCount, D3DConstantBuffer* pConstantBuffer, DWORD OffsetInVectors)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, BOOL PixelShader, UINT StartRegister, DWORD Vector4fCount, D3DConstantBuffer* pConstantBuffer, DWORD OffsetInVectors);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuLoadShaderConstantF4])(pDevice, PixelShader, StartRegister, Vector4fCount, pConstantBuffer, OffsetInVectors);
}

void WINAPI D3DDevice_GpuLoadShaderConstantF4Pointer(D3DDevice* pDevice, BOOL PixelShader, UINT StartRegister, CONST void* pConstantData, DWORD Vector4fCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, BOOL PixelShader, UINT StartRegister, CONST void* pConstantData, DWORD Vector4fCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuLoadShaderConstantF4Pointer])(pDevice, PixelShader, StartRegister, pConstantData, Vector4fCount);
}

void WINAPI D3DDevice_GpuLoadShadersFast(D3DDevice* pDevice, D3DVertexShader* pVertexShader, D3DPixelShader* pPixelShader, CONST GPUFLOW_CONSTANTS* pFlowConstants, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DVertexShader* pVertexShader, D3DPixelShader* pPixelShader, CONST GPUFLOW_CONSTANTS* pFlowConstants, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuLoadShadersFast])(pDevice, pVertexShader, pPixelShader, pFlowConstants, Flags);
}

void WINAPI D3DDevice_GpuSetAlphaRef(D3DDevice* pDevice, float Ref)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, float Ref);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuSetAlphaRef])(pDevice, Ref);
}

void WINAPI D3DDevice_GpuSetBlendControl(D3DDevice* pDevice, DWORD RenderTargetIndex, DWORD BlendControl)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD RenderTargetIndex, DWORD BlendControl);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuSetBlendControl])(pDevice, RenderTargetIndex, BlendControl);
}

void WINAPI D3DDevice_GpuSetBlendFactor(D3DDevice* pDevice, float r, float g, float b, float a)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, float r, float g, float b, float a);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuSetBlendFactor])(pDevice, r, g, b, a);
}

void WINAPI D3DDevice_GpuSetColorControl(D3DDevice* pDevice, DWORD ColorControl)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD ColorControl);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuSetColorControl])(pDevice, ColorControl);
}

void WINAPI D3DDevice_GpuSetColorMask(D3DDevice* pDevice, DWORD ColorMask)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD ColorMask);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuSetColorMask])(pDevice, ColorMask);
}

void WINAPI D3DDevice_GpuSetTextureFetchConstant(D3DDevice* pDevice, DWORD TextureFetchRegister, D3DBaseTexture* pTexture)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD TextureFetchRegister, D3DBaseTexture* pTexture);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuSetTextureFetchConstant])(pDevice, TextureFetchRegister, pTexture);
}

void WINAPI D3DDevice_GpuSetVertexFetchConstant(D3DDevice* pDevice, DWORD VertexFetchRegister, D3DVertexBuffer* pVertexBuffer0, DWORD OffsetInBytes0, D3DVertexBuffer* pVertexBuffer1, DWORD OffsetInBytes1, D3DVertexBuffer* pVertexBuffer2, DWORD OffsetInBytes2)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD VertexFetchRegister, D3DVertexBuffer* pVertexBuffer0, DWORD OffsetInBytes0, D3DVertexBuffer* pVertexBuffer1, DWORD OffsetInBytes1, D3DVertexBuffer* pVertexBuffer2, DWORD OffsetInBytes2);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_GpuSetVertexFetchConstant])(pDevice, VertexFetchRegister, pVertexBuffer0, OffsetInBytes0, pVertexBuffer1, OffsetInBytes1, pVertexBuffer2, OffsetInBytes2);
}

HRESULT WINAPI D3DDevice_InsertAsyncCommandBufferCall(D3DDevice* pDevice, D3DAsyncCommandBufferCall* pAsyncCommandBufferCall, DWORD PredicationSelect, DWORD Flags)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice, D3DAsyncCommandBufferCall* pAsyncCommandBufferCall, DWORD PredicationSelect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InsertAsyncCommandBufferCall])(pDevice, pAsyncCommandBufferCall, PredicationSelect, Flags);
}

D3DASYNCBLOCK WINAPI D3DDevice_InsertBlockOnAsyncResources(D3DDevice* pDevice, DWORD WriteCount, D3DResource* CONST* pWriteResourceList, DWORD ReadCount, D3DResource* CONST* pReadResourceList, DWORD Flags)
{
	typedef D3DASYNCBLOCK (WINAPI *fn_t)(D3DDevice* pDevice, DWORD WriteCount, D3DResource* CONST* pWriteResourceList, DWORD ReadCount, D3DResource* CONST* pReadResourceList, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InsertBlockOnAsyncResources])(pDevice, WriteCount, pWriteResourceList, ReadCount, pReadResourceList, Flags);
}

void WINAPI D3DDevice_InsertCallback(D3DDevice *pDevice, D3DCALLBACKTYPE Type, D3DCALLBACK pCallback, DWORD Context)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DCALLBACKTYPE Type, D3DCALLBACK pCallback, DWORD Context);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InsertCallback])(pDevice, Type, pCallback, Context);
}

DWORD WINAPI D3DDevice_InsertFence(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InsertFence])(pDevice);
}

DWORD WINAPI D3DDevice_InsertMarker(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InsertMarker])(pDevice);
}

void WINAPI D3DDevice_InvalidateGpuCache(D3DDevice* pDevice, void* pBaseAddress, DWORD Size, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, void* pBaseAddress, DWORD Size, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InvalidateGpuCache])(pDevice, pBaseAddress, Size, Flags);
}

void WINAPI D3DDevice_InvalidateResourceGpuCache(D3DDevice* pDevice, D3DResource* pResource, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DResource* pResource, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InvalidateResourceGpuCache])(pDevice, pResource, Flags);
}

HRESULT WINAPI D3DDevice_InvokeRenderPass(D3DDevice* pDevice)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_InvokeRenderPass])(pDevice);
}

BOOL WINAPI D3DDevice_IsBusy(D3DDevice *pDevice)
{
	typedef BOOL (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_IsBusy])(pDevice);
}

BOOL WINAPI D3DDevice_IsFencePending(DWORD Fence)
{
	typedef BOOL (WINAPI *fn_t)(DWORD Fence);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_IsFencePending])(Fence);
}

void WINAPI D3DDevice_Nop(D3DDevice* pDevice, DWORD Count)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Count);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Nop])(pDevice, Count);
}

HRESULT WINAPI D3DDevice_PersistDisplay(D3DDevice* pDevice, D3DTexture* pFrontBuffer, CONST D3DVIDEO_SCALER_PARAMETERS* pParameters)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice, D3DTexture* pFrontBuffer, CONST D3DVIDEO_SCALER_PARAMETERS* pParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_PersistDisplay])(pDevice, pFrontBuffer, pParameters);
}

void WINAPI D3DDevice_Present(D3DDevice *pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Present])(pDevice);
}

void WINAPI D3DDevice_QueryBufferSpace(D3DDevice* pDevice, DWORD* pUsed, DWORD* pRemaining)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD* pUsed, DWORD* pRemaining);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_QueryBufferSpace])(pDevice, pUsed, pRemaining);
}

void WINAPI D3DDevice_QuerySwapStatus(D3DDevice* pDevice, D3DSWAP_STATUS* pSwapStatus)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DSWAP_STATUS* pSwapStatus);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_QuerySwapStatus])(pDevice, pSwapStatus);
}

DWORD WINAPI D3DDevice_QueryThreadOwnership(D3DDevice* pDevice)
{
	typedef DWORD (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_QueryThreadOwnership])(pDevice);
}

ULONG WINAPI D3DDevice_Release(D3DDevice *pDevice)
{
	typedef ULONG (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Release])(pDevice);
}

void WINAPI D3DDevice_ReleaseThreadOwnership(D3DDevice* pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_ReleaseThreadOwnership])(pDevice);
}

void WINAPI D3DDevice_RenderSystemUI(D3DDevice *pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_RenderSystemUI])(pDevice);
}

HRESULT WINAPI D3DDevice_Reset(D3DDevice *pDevice, D3DPRESENT_PARAMETERS *pPresentationParameters)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice *pDevice, D3DPRESENT_PARAMETERS *pPresentationParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Reset])(pDevice, pPresentationParameters);
}

void WINAPI D3DDevice_Resolve(D3DDevice* pDevice, DWORD Flags, CONST D3DRECT *pSourceRect, D3DBaseTexture *pDestTexture, CONST D3DPOINT *pDestPoint, UINT DestLevel, UINT DestSliceOrFace, CONST D3DVECTOR4* pClearColor, float ClearZ, DWORD ClearStencil, CONST D3DRESOLVE_PARAMETERS* pParameters)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags, CONST D3DRECT *pSourceRect, D3DBaseTexture *pDestTexture, CONST D3DPOINT *pDestPoint, UINT DestLevel, UINT DestSliceOrFace, CONST D3DVECTOR4* pClearColor, float ClearZ, DWORD ClearStencil, CONST D3DRESOLVE_PARAMETERS* pParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Resolve])(pDevice, Flags, pSourceRect, pDestTexture, pDestPoint, DestLevel, DestSliceOrFace, pClearColor, ClearZ, ClearStencil, pParameters);
}

void WINAPI D3DDevice_Resume(D3DDevice* pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Resume])(pDevice);
}

void WINAPI D3DDevice_RunCommandBuffer(D3DDevice* pDevice, D3DCommandBuffer* pD3dCommandBuffer, DWORD PredicationSelect)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DCommandBuffer* pD3dCommandBuffer, DWORD PredicationSelect);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_RunCommandBuffer])(pDevice, pD3dCommandBuffer, PredicationSelect);
}

void WINAPI D3DDevice_SetBlendState(D3DDevice* pDevice, DWORD RenderTargetIndex, D3DBLENDSTATE BlendState)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD RenderTargetIndex, D3DBLENDSTATE BlendState);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetBlendState])(pDevice, RenderTargetIndex, BlendState);
}

void WINAPI D3DDevice_SetBlockCallback(D3DDevice* pDevice, DWORD Flags, D3DBLOCKCALLBACK pCallback)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags, D3DBLOCKCALLBACK pCallback);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetBlockCallback])(pDevice, Flags, pCallback);
}

void WINAPI D3DDevice_SetClipPlane(D3DDevice *pDevice, DWORD Index, CONST float* pPlane)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD Index, CONST float* pPlane);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetClipPlane])(pDevice, Index, pPlane);
}

void WINAPI D3DDevice_SetCommandBufferPredication(D3DDevice* pDevice, DWORD TilePredication, DWORD RunPredication)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD TilePredication, DWORD RunPredication);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetCommandBufferPredication])(pDevice, TilePredication, RunPredication);
}

void WINAPI D3DDevice_SetDepthStencilSurface(D3DDevice *pDevice, D3DSurface *pZStencilSurface)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DSurface *pZStencilSurface);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetDepthStencilSurface])(pDevice, pZStencilSurface);
}

void WINAPI D3DDevice_SetFVF(D3DDevice *pDevice, DWORD FVF)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD FVF);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetFVF])(pDevice, FVF);
}

void WINAPI D3DDevice_SetGammaRamp(D3DDevice *pDevice, DWORD UnusedFlags, CONST D3DGAMMARAMP *pRamp)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD UnusedFlags, CONST D3DGAMMARAMP *pRamp);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetGammaRamp])(pDevice, UnusedFlags, pRamp);
}

void WINAPI D3DDevice_SetHangCallback(D3DDevice* pDevice, D3DHANGCALLBACK pCallback)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DHANGCALLBACK pCallback);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetHangCallback])(pDevice, pCallback);
}

void WINAPI D3DDevice_SetIndices(D3DDevice *pDevice, D3DIndexBuffer *pIndexData)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DIndexBuffer *pIndexData);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetIndices])(pDevice, pIndexData);
}

void WINAPI D3DDevice_SetPWLGamma(D3DDevice *pDevice, DWORD Flags, CONST D3DPWLGAMMA *pRamp)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD Flags, CONST D3DPWLGAMMA *pRamp);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetPWLGamma])(pDevice, Flags, pRamp);
}

void WINAPI D3DDevice_SetPatchablePredication(D3DDevice* pDevice, DWORD PredicationMask, DWORD Identifier)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD PredicationMask, DWORD Identifier);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetPatchablePredication])(pDevice, PredicationMask, Identifier);
}

void WINAPI D3DDevice_SetPixelShader(D3DDevice *pDevice, D3DPixelShader* pShader)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DPixelShader* pShader);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetPixelShader])(pDevice, pShader);
}

void WINAPI D3DDevice_SetPixelShaderConstantB(D3DDevice *pDevice, UINT StartRegister, CONST BOOL *pConstantData, UINT BoolCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, CONST BOOL *pConstantData, UINT BoolCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetPixelShaderConstantB])(pDevice, StartRegister, pConstantData, BoolCount);
}

void WINAPI D3DDevice_SetPixelShaderConstantFN(D3DDevice *pDevice, UINT StartRegister, CONST float *pConstantData, DWORD Vector4fCount, UINT64 PendingMask1)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, CONST float *pConstantData, DWORD Vector4fCount, UINT64 PendingMask1);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetPixelShaderConstantFN])(pDevice, StartRegister, pConstantData, Vector4fCount, PendingMask1);
}

void WINAPI D3DDevice_SetPixelShaderConstantI(D3DDevice *pDevice, UINT StartRegister, CONST int *pConstantData, DWORD Vector4iCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, CONST int *pConstantData, DWORD Vector4iCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetPixelShaderConstantI])(pDevice, StartRegister, pConstantData, Vector4iCount);
}

void WINAPI D3DDevice_SetPredication(D3DDevice* pDevice, DWORD PredicationMask)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD PredicationMask);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetPredication])(pDevice, PredicationMask);
}

void WINAPI D3DDevice_SetRenderState_AlphaBlendEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_AlphaBlendEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_AlphaFunc(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_AlphaFunc])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_AlphaRef(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_AlphaRef])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_AlphaTestEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_AlphaTestEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_AlphaToMaskEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_AlphaToMaskEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_AlphaToMaskOffsets(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_AlphaToMaskOffsets])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_BlendFactor(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_BlendFactor])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_BlendOp(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_BlendOp])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_BlendOpAlpha(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_BlendOpAlpha])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Buffer2Frames(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Buffer2Frames])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CCWStencilFail(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CCWStencilFail])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CCWStencilFunc(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CCWStencilFunc])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CCWStencilMask(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CCWStencilMask])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CCWStencilPass(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CCWStencilPass])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CCWStencilRef(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CCWStencilRef])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CCWStencilWriteMask(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CCWStencilWriteMask])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CCWStencilZFail(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CCWStencilZFail])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ClipPlaneEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ClipPlaneEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ColorWriteEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ColorWriteEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ColorWriteEnable1(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ColorWriteEnable1])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ColorWriteEnable2(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ColorWriteEnable2])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ColorWriteEnable3(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ColorWriteEnable3])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_CullMode(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_CullMode])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_DepthBias(D3DDevice* pDevice, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_DepthBias])(pDevice, FloatAsDword);
}

void WINAPI D3DDevice_SetRenderState_DestBlend(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_DestBlend])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_DestBlendAlpha(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_DestBlendAlpha])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_DiscardBand_X(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_DiscardBand_X])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_DiscardBand_Y(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_DiscardBand_Y])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_FillMode(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_FillMode])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_GuardBand_X(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_GuardBand_X])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_GuardBand_Y(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_GuardBand_Y])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HalfPixelOffset(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HalfPixelOffset])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HiStencilEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HiStencilEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HiStencilFunc(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HiStencilFunc])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HiStencilRef(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HiStencilRef])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HiStencilWriteEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HiStencilWriteEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HiZEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HiZEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HiZWriteEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HiZWriteEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HighPrecisionBlendEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HighPrecisionBlendEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HighPrecisionBlendEnable1(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HighPrecisionBlendEnable1])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HighPrecisionBlendEnable2(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HighPrecisionBlendEnable2])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_HighPrecisionBlendEnable3(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_HighPrecisionBlendEnable3])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_LastPixel(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_LastPixel])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_LineWidth(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_LineWidth])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_MaxTessellationLevel(D3DDevice* pDevice, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_MaxTessellationLevel])(pDevice, FloatAsDword);
}

void WINAPI D3DDevice_SetRenderState_MinTessellationLevel(D3DDevice* pDevice, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_MinTessellationLevel])(pDevice, FloatAsDword);
}

void WINAPI D3DDevice_SetRenderState_MultiSampleAntiAlias(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_MultiSampleAntiAlias])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_MultiSampleMask(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_MultiSampleMask])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_PointSize(D3DDevice* pDevice, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PointSize])(pDevice, FloatAsDword);
}

void WINAPI D3DDevice_SetRenderState_PointSizeMax(D3DDevice* pDevice, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PointSizeMax])(pDevice, FloatAsDword);
}

void WINAPI D3DDevice_SetRenderState_PointSizeMin(D3DDevice* pDevice, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PointSizeMin])(pDevice, FloatAsDword);
}

void WINAPI D3DDevice_SetRenderState_PointSpriteEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PointSpriteEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_PresentImmediateThreshold(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PresentImmediateThreshold])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_PresentInterval(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PresentInterval])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_PrimitiveResetEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PrimitiveResetEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_PrimitiveResetIndex(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_PrimitiveResetIndex])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ScissorTestEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ScissorTestEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_SeparateAlphaBlendEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_SeparateAlphaBlendEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_SlopeScaleDepthBias(D3DDevice* pDevice, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_SlopeScaleDepthBias])(pDevice, FloatAsDword);
}

void WINAPI D3DDevice_SetRenderState_SrcBlend(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_SrcBlend])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_SrcBlendAlpha(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_SrcBlendAlpha])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilFail(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilFail])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilFunc(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilFunc])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilMask(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilMask])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilPass(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilPass])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilRef(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilRef])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilWriteMask(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilWriteMask])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_StencilZFail(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_StencilZFail])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_TessellationMode(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_TessellationMode])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_TwoSidedStencilMode(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_TwoSidedStencilMode])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ViewportEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ViewportEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap0(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap0])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap1(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap1])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap10(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap10])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap11(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap11])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap12(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap12])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap13(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap13])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap14(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap14])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap15(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap15])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap2(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap2])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap3(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap3])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap4(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap4])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap5(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap5])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap6(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap6])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap7(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap7])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap8(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap8])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_Wrap9(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_Wrap9])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ZEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ZEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ZFunc(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ZFunc])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderState_ZWriteEnable(D3DDevice* pDevice, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderState_ZWriteEnable])(pDevice, Value);
}

void WINAPI D3DDevice_SetRenderTarget(D3DDevice *pDevice, DWORD RenderTargetIndex, D3DSurface *pRenderTarget)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD RenderTargetIndex, D3DSurface *pRenderTarget);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderTarget])(pDevice, RenderTargetIndex, pRenderTarget);
}

void WINAPI D3DDevice_SetRenderTarget_External(D3DDevice *pDevice, DWORD RenderTargetIndex, D3DSurface *pRenderTarget)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD RenderTargetIndex, D3DSurface *pRenderTarget);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRenderTarget_External])(pDevice, RenderTargetIndex, pRenderTarget);
}

HRESULT WINAPI D3DDevice_SetRingBufferParameters(D3DDevice* pDevice, CONST D3DRING_BUFFER_PARAMETERS *pParameters)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice, CONST D3DRING_BUFFER_PARAMETERS *pParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetRingBufferParameters])(pDevice, pParameters);
}

void WINAPI D3DDevice_SetSafeLevel(D3DDevice* pDevice, DWORD Flags, DWORD Level)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags, DWORD Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSafeLevel])(pDevice, Flags, Level);
}

void WINAPI D3DDevice_SetSamplerState_AddressU(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_AddressU])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_AddressV(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_AddressV])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_AddressW(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_AddressW])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_AnisotropyBias(D3DDevice* pDevice, DWORD Sampler, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_AnisotropyBias])(pDevice, Sampler, FloatAsDword);
}

void WINAPI D3DDevice_SetSamplerState_BorderColor(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_BorderColor])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_HGradientExpBias(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_HGradientExpBias])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MagFilter(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MagFilter])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MagFilterZ(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MagFilterZ])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MaxAnisotropy(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MaxAnisotropy])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MaxMipLevel(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MaxMipLevel])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MinFilter(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MinFilter])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MinFilterZ(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MinFilterZ])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MinMipLevel(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MinMipLevel])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MipFilter(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MipFilter])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_MipMapLodBias(D3DDevice* pDevice, DWORD Sampler, DWORD FloatAsDword)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD FloatAsDword);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_MipMapLodBias])(pDevice, Sampler, FloatAsDword);
}

void WINAPI D3DDevice_SetSamplerState_PointBorderEnable(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_PointBorderEnable])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_SeparateZFilterEnable(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_SeparateZFilterEnable])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_TrilinearThreshold(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_TrilinearThreshold])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_VGradientExpBias(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_VGradientExpBias])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetSamplerState_WhiteBorderColorW(D3DDevice* pDevice, DWORD Sampler, DWORD Value)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Sampler, DWORD Value);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSamplerState_WhiteBorderColorW])(pDevice, Sampler, Value);
}

void WINAPI D3DDevice_SetScissorRect(D3DDevice* pDevice, CONST RECT* pRect)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, CONST RECT* pRect);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetScissorRect])(pDevice, pRect);
}

void WINAPI D3DDevice_SetScreenExtentQueryMode(D3DDevice* pDevice, D3DSCREENEXTENTQUERYMODE Mode)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DSCREENEXTENTQUERYMODE Mode);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetScreenExtentQueryMode])(pDevice, Mode);
}

void WINAPI D3DDevice_SetShaderGPRAllocation(D3DDevice* pDevice, DWORD Flags, DWORD VertexShaderCount, DWORD PixelShaderCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags, DWORD VertexShaderCount, DWORD PixelShaderCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetShaderGPRAllocation])(pDevice, Flags, VertexShaderCount, PixelShaderCount);
}

void WINAPI D3DDevice_SetShaderInstructionAllocation(D3DDevice* pDevice, DWORD Flags, DWORD VertexShaderBase, DWORD PixelShaderBase)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags, DWORD VertexShaderBase, DWORD PixelShaderBase);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetShaderInstructionAllocation])(pDevice, Flags, VertexShaderBase, PixelShaderBase);
}

void WINAPI D3DDevice_SetStreamSource(D3DDevice *pDevice, UINT StreamNumber, D3DVertexBuffer *pStreamData, UINT OffsetInBytes, UINT Stride, UINT64 PendingMask3)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StreamNumber, D3DVertexBuffer *pStreamData, UINT OffsetInBytes, UINT Stride, UINT64 PendingMask3);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetStreamSource])(pDevice, StreamNumber, pStreamData, OffsetInBytes, Stride, PendingMask3);
}

void WINAPI D3DDevice_SetSurfaces(D3DDevice* pDevice, CONST D3DSURFACES* pSurfaces, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, CONST D3DSURFACES* pSurfaces, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSurfaces])(pDevice, pSurfaces, Flags);
}

void WINAPI D3DDevice_SetSwapCallback(D3DDevice *pDevice, D3DSWAPCALLBACK pCallback)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DSWAPCALLBACK pCallback);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSwapCallback])(pDevice, pCallback);
}

void WINAPI D3DDevice_SetSwapMode(D3DDevice* pDevice, BOOL Asynchronous)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, BOOL Asynchronous);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetSwapMode])(pDevice, Asynchronous);
}

void WINAPI D3DDevice_SetTexture(D3DDevice *pDevice, DWORD Sampler, D3DBaseTexture *pTexture, UINT64 PendingMask3)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, DWORD Sampler, D3DBaseTexture *pTexture, UINT64 PendingMask3);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetTexture])(pDevice, Sampler, pTexture, PendingMask3);
}

void WINAPI D3DDevice_SetTextureFetchConstant(D3DDevice* pDevice, UINT TextureFetchRegister, D3DBaseTexture* pTexture)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, UINT TextureFetchRegister, D3DBaseTexture* pTexture);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetTextureFetchConstant])(pDevice, TextureFetchRegister, pTexture);
}

void WINAPI D3DDevice_SetThreadOwnership(D3DDevice* pDevice, DWORD ThreadID)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD ThreadID);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetThreadOwnership])(pDevice, ThreadID);
}

void WINAPI D3DDevice_SetVertexDeclaration(D3DDevice* pDevice, D3DVertexDeclaration *pDecl)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DVertexDeclaration *pDecl);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetVertexDeclaration])(pDevice, pDecl);
}

void WINAPI D3DDevice_SetVertexFetchConstant(D3DDevice* pDevice, UINT VertexFetchRegister, D3DVertexBuffer* pVertexBuffer, UINT Offset)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, UINT VertexFetchRegister, D3DVertexBuffer* pVertexBuffer, UINT Offset);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetVertexFetchConstant])(pDevice, VertexFetchRegister, pVertexBuffer, Offset);
}

void WINAPI D3DDevice_SetVertexShader(D3DDevice *pDevice, D3DVertexShader *pShader)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DVertexShader *pShader);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetVertexShader])(pDevice, pShader);
}

void WINAPI D3DDevice_SetVertexShaderConstantB(D3DDevice *pDevice, UINT StartRegister, CONST BOOL *pConstantData, UINT BoolCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, CONST BOOL *pConstantData, UINT BoolCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetVertexShaderConstantB])(pDevice, StartRegister, pConstantData, BoolCount);
}

void WINAPI D3DDevice_SetVertexShaderConstantFN(D3DDevice *pDevice, UINT StartRegister, CONST float *pConstantData, DWORD Vector4fCount, UINT64 PendingMask0)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, CONST float *pConstantData, DWORD Vector4fCount, UINT64 PendingMask0);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetVertexShaderConstantFN])(pDevice, StartRegister, pConstantData, Vector4fCount, PendingMask0);
}

void WINAPI D3DDevice_SetVertexShaderConstantI(D3DDevice *pDevice, UINT StartRegister, CONST int *pConstantData, DWORD Vector4iCount)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, UINT StartRegister, CONST int *pConstantData, DWORD Vector4iCount);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetVertexShaderConstantI])(pDevice, StartRegister, pConstantData, Vector4iCount);
}

void WINAPI D3DDevice_SetVerticalBlankCallback(D3DDevice *pDevice, D3DVBLANKCALLBACK pCallback)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DVBLANKCALLBACK pCallback);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetVerticalBlankCallback])(pDevice, pCallback);
}

void WINAPI D3DDevice_SetViewport(D3DDevice *pDevice, CONST D3DVIEWPORT9 *pViewport)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, CONST D3DVIEWPORT9 *pViewport);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetViewport])(pDevice, pViewport);
}

void WINAPI D3DDevice_SetViewportF(D3DDevice *pDevice, CONST D3DVIEWPORTF9* pViewportF)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, CONST D3DVIEWPORTF9* pViewportF);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SetViewportF])(pDevice, pViewportF);
}

void WINAPI D3DDevice_SignalAsyncResources(D3DDevice* pDevice, D3DASYNCBLOCK AsyncBlock)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DASYNCBLOCK AsyncBlock);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SignalAsyncResources])(pDevice, AsyncBlock);
}

void WINAPI D3DDevice_Suspend(D3DDevice* pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Suspend])(pDevice);
}

void WINAPI D3DDevice_Swap(D3DDevice *pDevice, D3DBaseTexture* pFrontBuffer, CONST D3DVIDEO_SCALER_PARAMETERS* pParameters)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice, D3DBaseTexture* pFrontBuffer, CONST D3DVIDEO_SCALER_PARAMETERS* pParameters);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_Swap])(pDevice, pFrontBuffer, pParameters);
}

void WINAPI D3DDevice_SynchronizeToPresentationInterval(D3DDevice *pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_SynchronizeToPresentationInterval])(pDevice);
}

void WINAPI D3DDevice_UnsetAll(D3DDevice* pDevice)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_UnsetAll])(pDevice);
}

void WINAPI D3DDevice_XpsBegin(D3DDevice* pDevice, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_XpsBegin])(pDevice, Flags);
}

HRESULT WINAPI D3DDevice_XpsEnd(D3DDevice* pDevice)
{
	typedef HRESULT (WINAPI *fn_t)(D3DDevice* pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_XpsEnd])(pDevice);
}

void WINAPI D3DDevice_XpsSetCallback(D3DDevice* pDevice, D3DXpsCallback pCallback, void* pContext, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, D3DXpsCallback pCallback, void* pContext, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_XpsSetCallback])(pDevice, pCallback, pContext, Flags);
}

void WINAPI D3DDevice_XpsSetPredication(D3DDevice* pDevice, DWORD Predication)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD Predication);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_XpsSetPredication])(pDevice, Predication);
}

void WINAPI D3DDevice_XpsSetPredicationFromQuery(D3DDevice* pDevice, IDirect3DQuery9* pQuery)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, IDirect3DQuery9* pQuery);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_XpsSetPredicationFromQuery])(pDevice, pQuery);
}

void WINAPI D3DDevice_XpsSetPredicationFromVisibility(D3DDevice* pDevice, HANDLE VisibilityHandle)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, HANDLE VisibilityHandle);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_XpsSetPredicationFromVisibility])(pDevice, VisibilityHandle);
}

void WINAPI D3DDevice_XpsSubmit(D3DDevice* pDevice, DWORD InstanceCount, CONST void* pData, DWORD Size)
{
	typedef void (WINAPI *fn_t)(D3DDevice* pDevice, DWORD InstanceCount, CONST void* pData, DWORD Size);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DDevice_XpsSubmit])(pDevice, InstanceCount, pData, Size);
}

void* WINAPI D3DIndexBuffer_AsyncLock(D3DIndexBuffer *pThis, D3DASYNCBLOCK AsyncBlock, UINT OffsetToLock, UINT SizeToLock, DWORD Flags)
{
	typedef void* (WINAPI *fn_t)(D3DIndexBuffer *pThis, D3DASYNCBLOCK AsyncBlock, UINT OffsetToLock, UINT SizeToLock, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DIndexBuffer_AsyncLock])(pThis, AsyncBlock, OffsetToLock, SizeToLock, Flags);
}

void WINAPI D3DIndexBuffer_GetDesc(D3DIndexBuffer *pThis, D3DINDEXBUFFER_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DIndexBuffer *pThis, D3DINDEXBUFFER_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DIndexBuffer_GetDesc])(pThis, pDesc);
}

void* WINAPI D3DIndexBuffer_Lock(D3DIndexBuffer *pThis, UINT OffsetToLock, UINT SizeToLock, DWORD Flags)
{
	typedef void* (WINAPI *fn_t)(D3DIndexBuffer *pThis, UINT OffsetToLock, UINT SizeToLock, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DIndexBuffer_Lock])(pThis, OffsetToLock, SizeToLock, Flags);
}

void WINAPI D3DIndexBuffer_Unlock(D3DIndexBuffer *pThis)
{
	typedef void (WINAPI *fn_t)(D3DIndexBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DIndexBuffer_Unlock])(pThis);
}

void WINAPI D3DLineTexture_AsyncLockRect(D3DLineTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DLineTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DLineTexture_AsyncLockRect])(pThis, AsyncBlock, Level, pLockedRect, pRect, Flags);
}

void WINAPI D3DLineTexture_GetLevelDesc(D3DLineTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DLineTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DLineTexture_GetLevelDesc])(pThis, Level, pDesc);
}

D3DSurface* WINAPI D3DLineTexture_GetSurfaceLevel(D3DLineTexture *pThis, UINT Level)
{
	typedef D3DSurface* (WINAPI *fn_t)(D3DLineTexture *pThis, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DLineTexture_GetSurfaceLevel])(pThis, Level);
}

void WINAPI D3DLineTexture_LockRect(D3DLineTexture *pThis, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DLineTexture *pThis, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DLineTexture_LockRect])(pThis, Level, pLockedRect, pRect, Flags);
}

void WINAPI D3DLineTexture_UnlockRect(D3DLineTexture *pThis, UINT Level)
{
	typedef void (WINAPI *fn_t)(D3DLineTexture *pThis, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DLineTexture_UnlockRect])(pThis, Level);
}

UINT WINAPI D3DOcclusionQueryBatch_Issue(D3DOcclusionQueryBatch *pThis)
{
	typedef UINT (WINAPI *fn_t)(D3DOcclusionQueryBatch *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DOcclusionQueryBatch_Issue])(pThis);
}

void* WINAPI D3DOcclusionQueryBatch_Lock(D3DOcclusionQueryBatch *pThis)
{
	typedef void* (WINAPI *fn_t)(D3DOcclusionQueryBatch *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DOcclusionQueryBatch_Lock])(pThis);
}

void WINAPI D3DOcclusionQueryBatch_Reset(D3DOcclusionQueryBatch *pThis)
{
	typedef void (WINAPI *fn_t)(D3DOcclusionQueryBatch *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DOcclusionQueryBatch_Reset])(pThis);
}

void WINAPI D3DOcclusionQueryBatch_Unlock(D3DOcclusionQueryBatch *pThis)
{
	typedef void (WINAPI *fn_t)(D3DOcclusionQueryBatch *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DOcclusionQueryBatch_Unlock])(pThis);
}

void* WINAPI D3DPerfCounterBatch_Lock(D3DPerfCounterBatch *pThis)
{
	typedef void* (WINAPI *fn_t)(D3DPerfCounterBatch *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounterBatch_Lock])(pThis);
}

void WINAPI D3DPerfCounterBatch_Reset(D3DPerfCounterBatch *pThis)
{
	typedef void (WINAPI *fn_t)(D3DPerfCounterBatch *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounterBatch_Reset])(pThis);
}

void WINAPI D3DPerfCounterBatch_Unlock(D3DPerfCounterBatch *pThis)
{
	typedef void (WINAPI *fn_t)(D3DPerfCounterBatch *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounterBatch_Unlock])(pThis);
}

ULONG WINAPI D3DPerfCounters_AddRef(D3DPerfCounters *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DPerfCounters *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounters_AddRef])(pThis);
}

void WINAPI D3DPerfCounters_BlockUntilNotBusy(D3DPerfCounters *pThis)
{
	typedef void (WINAPI *fn_t)(D3DPerfCounters *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounters_BlockUntilNotBusy])(pThis);
}

UINT WINAPI D3DPerfCounters_GetNumPasses(D3DPerfCounters* pThis)
{
	typedef UINT (WINAPI *fn_t)(D3DPerfCounters* pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounters_GetNumPasses])(pThis);
}

HRESULT WINAPI D3DPerfCounters_GetValues(D3DPerfCounters *pThis, D3DPERFCOUNTER_VALUES* pValues, UINT PassIndex, DWORD* pPassType)
{
	typedef HRESULT (WINAPI *fn_t)(D3DPerfCounters *pThis, D3DPERFCOUNTER_VALUES* pValues, UINT PassIndex, DWORD* pPassType);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounters_GetValues])(pThis, pValues, PassIndex, pPassType);
}

BOOL WINAPI D3DPerfCounters_IsBusy(D3DPerfCounters *pThis)
{
	typedef BOOL (WINAPI *fn_t)(D3DPerfCounters *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounters_IsBusy])(pThis);
}

ULONG WINAPI D3DPerfCounters_Release(D3DPerfCounters *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DPerfCounters *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPerfCounters_Release])(pThis);
}

void WINAPI D3DPixelShader_GetFunction(D3DPixelShader *pThis, void *pData, UINT* pSizeOfData)
{
	typedef void (WINAPI *fn_t)(D3DPixelShader *pThis, void *pData, UINT* pSizeOfData);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DPixelShader_GetFunction])(pThis, pData, pSizeOfData);
}

ULONG WINAPI D3DQuery_AddRef(D3DQuery *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DQuery *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DQuery_AddRef])(pThis);
}

HRESULT WINAPI D3DQuery_GetData(D3DQuery *pThis, void* pData, DWORD Size, DWORD GetDataFlags)
{
	typedef HRESULT (WINAPI *fn_t)(D3DQuery *pThis, void* pData, DWORD Size, DWORD GetDataFlags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DQuery_GetData])(pThis, pData, Size, GetDataFlags);
}

DWORD WINAPI D3DQuery_GetDataSize(D3DQuery *pThis)
{
	typedef DWORD (WINAPI *fn_t)(D3DQuery *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DQuery_GetDataSize])(pThis);
}

void WINAPI D3DQuery_GetDevice(D3DQuery *pThis, D3DDevice **ppDevice)
{
	typedef void (WINAPI *fn_t)(D3DQuery *pThis, D3DDevice **ppDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DQuery_GetDevice])(pThis, ppDevice);
}

D3DQUERYTYPE WINAPI D3DQuery_GetType(D3DQuery *pThis)
{
	typedef D3DQUERYTYPE (WINAPI *fn_t)(D3DQuery *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DQuery_GetType])(pThis);
}

void WINAPI D3DQuery_Issue(D3DQuery *pThis, DWORD IssueFlags)
{
	typedef void (WINAPI *fn_t)(D3DQuery *pThis, DWORD IssueFlags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DQuery_Issue])(pThis, IssueFlags);
}

ULONG WINAPI D3DQuery_Release(D3DQuery *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DQuery *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DQuery_Release])(pThis);
}

ULONG WINAPI D3DResource_AddRef(D3DResource *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DResource *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DResource_AddRef])(pThis);
}

void WINAPI D3DResource_BlockUntilNotBusy(D3DResource *pThis)
{
	typedef void (WINAPI *fn_t)(D3DResource *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DResource_BlockUntilNotBusy])(pThis);
}

void WINAPI D3DResource_GetDevice(D3DResource *pThis, D3DDevice **ppDevice)
{
	typedef void (WINAPI *fn_t)(D3DResource *pThis, D3DDevice **ppDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DResource_GetDevice])(pThis, ppDevice);
}

D3DRESOURCETYPE WINAPI D3DResource_GetType(D3DResource *pThis)
{
	typedef D3DRESOURCETYPE (WINAPI *fn_t)(D3DResource *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DResource_GetType])(pThis);
}

BOOL WINAPI D3DResource_IsBusy(D3DResource *pThis)
{
	typedef BOOL (WINAPI *fn_t)(D3DResource *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DResource_IsBusy])(pThis);
}

BOOL WINAPI D3DResource_IsSet(D3DResource *pThis, D3DDevice *pDevice)
{
	typedef BOOL (WINAPI *fn_t)(D3DResource *pThis, D3DDevice *pDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DResource_IsSet])(pThis, pDevice);
}

ULONG WINAPI D3DResource_Release(D3DResource *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DResource *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DResource_Release])(pThis);
}

ULONG WINAPI D3DStateBlock_AddRef(D3DStateBlock *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DStateBlock *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DStateBlock_AddRef])(pThis);
}

void WINAPI D3DStateBlock_Apply(D3DStateBlock *pThis)
{
	typedef void (WINAPI *fn_t)(D3DStateBlock *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DStateBlock_Apply])(pThis);
}

void WINAPI D3DStateBlock_Capture(D3DStateBlock *pThis)
{
	typedef void (WINAPI *fn_t)(D3DStateBlock *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DStateBlock_Capture])(pThis);
}

void WINAPI D3DStateBlock_GetDevice(D3DStateBlock *pThis, D3DDevice **ppDevice)
{
	typedef void (WINAPI *fn_t)(D3DStateBlock *pThis, D3DDevice **ppDevice);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DStateBlock_GetDevice])(pThis, ppDevice);
}

ULONG WINAPI D3DStateBlock_Release(D3DStateBlock *pThis)
{
	typedef ULONG (WINAPI *fn_t)(D3DStateBlock *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DStateBlock_Release])(pThis);
}

void WINAPI D3DSurface_AsyncLockRect(D3DSurface *pThis, D3DASYNCBLOCK AsyncBlock, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DSurface *pThis, D3DASYNCBLOCK AsyncBlock, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DSurface_AsyncLockRect])(pThis, AsyncBlock, pLockedRect, pRect, Flags);
}

void* WINAPI D3DSurface_GetContainer(D3DSurface *pThis, REFIID UnusedRiid)
{
	typedef void* (WINAPI *fn_t)(D3DSurface *pThis, REFIID UnusedRiid);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DSurface_GetContainer])(pThis, UnusedRiid);
}

void WINAPI D3DSurface_GetDesc(D3DSurface *pThis, D3DSURFACE_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DSurface *pThis, D3DSURFACE_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DSurface_GetDesc])(pThis, pDesc);
}

void WINAPI D3DSurface_LockRect(D3DSurface *pThis, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DSurface *pThis, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DSurface_LockRect])(pThis, pLockedRect, pRect, Flags);
}

void WINAPI D3DSurface_UnlockRect(D3DSurface *pThis)
{
	typedef void (WINAPI *fn_t)(D3DSurface *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DSurface_UnlockRect])(pThis);
}

void WINAPI D3DTexture_AsyncLockRect(D3DTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DTexture *pThis, D3DASYNCBLOCK AsyncBlock, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DTexture_AsyncLockRect])(pThis, AsyncBlock, Level, pLockedRect, pRect, Flags);
}

void WINAPI D3DTexture_GetLevelDesc(D3DTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DTexture *pThis, UINT Level, D3DSURFACE_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DTexture_GetLevelDesc])(pThis, Level, pDesc);
}

D3DSurface* WINAPI D3DTexture_GetSurfaceLevel(D3DTexture *pThis, UINT Level)
{
	typedef D3DSurface* (WINAPI *fn_t)(D3DTexture *pThis, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DTexture_GetSurfaceLevel])(pThis, Level);
}

void WINAPI D3DTexture_LockRect(D3DTexture *pThis, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DTexture *pThis, UINT Level, D3DLOCKED_RECT *pLockedRect, CONST RECT *pRect, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DTexture_LockRect])(pThis, Level, pLockedRect, pRect, Flags);
}

void WINAPI D3DTexture_UnlockRect(D3DTexture *pThis, UINT Level)
{
	typedef void (WINAPI *fn_t)(D3DTexture *pThis, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DTexture_UnlockRect])(pThis, Level);
}

void* WINAPI D3DVertexBuffer_AsyncLock(D3DVertexBuffer *pThis, D3DASYNCBLOCK AsyncBlock, UINT OffsetToLock, UINT SizeToLock, DWORD Flags)
{
	typedef void* (WINAPI *fn_t)(D3DVertexBuffer *pThis, D3DASYNCBLOCK AsyncBlock, UINT OffsetToLock, UINT SizeToLock, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexBuffer_AsyncLock])(pThis, AsyncBlock, OffsetToLock, SizeToLock, Flags);
}

void WINAPI D3DVertexBuffer_GetDesc(D3DVertexBuffer *pThis, D3DVERTEXBUFFER_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DVertexBuffer *pThis, D3DVERTEXBUFFER_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexBuffer_GetDesc])(pThis, pDesc);
}

void* WINAPI D3DVertexBuffer_Lock(D3DVertexBuffer *pThis, UINT OffsetToLock, UINT SizeToLock, DWORD Flags)
{
	typedef void* (WINAPI *fn_t)(D3DVertexBuffer *pThis, UINT OffsetToLock, UINT SizeToLock, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexBuffer_Lock])(pThis, OffsetToLock, SizeToLock, Flags);
}

void WINAPI D3DVertexBuffer_Unlock(D3DVertexBuffer *pThis)
{
	typedef void (WINAPI *fn_t)(D3DVertexBuffer *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexBuffer_Unlock])(pThis);
}

void WINAPI D3DVertexDeclaration_GetDeclaration(D3DVertexDeclaration *pThis, D3DVERTEXELEMENT9 *pDecl, UINT *pNumElements)
{
	typedef void (WINAPI *fn_t)(D3DVertexDeclaration *pThis, D3DVERTEXELEMENT9 *pDecl, UINT *pNumElements);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexDeclaration_GetDeclaration])(pThis, pDecl, pNumElements);
}

void WINAPI D3DVertexShader_Bind(D3DVertexShader *pThis, DWORD Flags, D3DVertexDeclaration* pVertexDeclaration, CONST DWORD* pStreamStrides, D3DPixelShader* pPixelShader)
{
	typedef void (WINAPI *fn_t)(D3DVertexShader *pThis, DWORD Flags, D3DVertexDeclaration* pVertexDeclaration, CONST DWORD* pStreamStrides, D3DPixelShader* pPixelShader);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexShader_Bind])(pThis, Flags, pVertexDeclaration, pStreamStrides, pPixelShader);
}

void WINAPI D3DVertexShader_GetFunction(D3DVertexShader *pThis, void *pData, UINT* pSizeOfData)
{
	typedef void (WINAPI *fn_t)(D3DVertexShader *pThis, void *pData, UINT* pSizeOfData);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexShader_GetFunction])(pThis, pData, pSizeOfData);
}

BOOL WINAPI D3DVertexShader_IsBound(D3DVertexShader *pThis)
{
	typedef BOOL (WINAPI *fn_t)(D3DVertexShader *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVertexShader_IsBound])(pThis);
}

void WINAPI D3DVolumeTexture_GetLevelDesc(D3DVolumeTexture *pThis, UINT Level, D3DVOLUME_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DVolumeTexture *pThis, UINT Level, D3DVOLUME_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolumeTexture_GetLevelDesc])(pThis, Level, pDesc);
}

D3DVolume* WINAPI D3DVolumeTexture_GetVolumeLevel(D3DVolumeTexture *pThis, UINT Level)
{
	typedef D3DVolume* (WINAPI *fn_t)(D3DVolumeTexture *pThis, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolumeTexture_GetVolumeLevel])(pThis, Level);
}

void WINAPI D3DVolumeTexture_LockBox(D3DVolumeTexture *pThis, UINT Level, D3DLOCKED_BOX *pLockedVolume, CONST D3DBOX *pBox, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DVolumeTexture *pThis, UINT Level, D3DLOCKED_BOX *pLockedVolume, CONST D3DBOX *pBox, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolumeTexture_LockBox])(pThis, Level, pLockedVolume, pBox, Flags);
}

void WINAPI D3DVolumeTexture_UnlockBox(D3DVolumeTexture *pThis, UINT Level)
{
	typedef void (WINAPI *fn_t)(D3DVolumeTexture *pThis, UINT Level);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolumeTexture_UnlockBox])(pThis, Level);
}

void* WINAPI D3DVolume_GetContainer(D3DVolume *pThis, REFIID UnusedRiid)
{
	typedef void* (WINAPI *fn_t)(D3DVolume *pThis, REFIID UnusedRiid);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolume_GetContainer])(pThis, UnusedRiid);
}

void WINAPI D3DVolume_GetDesc(D3DVolume *pThis, D3DVOLUME_DESC *pDesc)
{
	typedef void (WINAPI *fn_t)(D3DVolume *pThis, D3DVOLUME_DESC *pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolume_GetDesc])(pThis, pDesc);
}

void WINAPI D3DVolume_LockBox(D3DVolume *pThis, D3DLOCKED_BOX *pLockedVolume, CONST D3DBOX *pBox, DWORD Flags)
{
	typedef void (WINAPI *fn_t)(D3DVolume *pThis, D3DLOCKED_BOX *pLockedVolume, CONST D3DBOX *pBox, DWORD Flags);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolume_LockBox])(pThis, pLockedVolume, pBox, Flags);
}

void WINAPI D3DVolume_UnlockBox(D3DVolume *pThis)
{
	typedef void (WINAPI *fn_t)(D3DVolume *pThis);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DVolume_UnlockBox])(pThis);
}

HRESULT WINAPI D3DXCompileShader(LPCSTR pSrcData, UINT SrcDataLen, CONST D3DXMACRO* pDefines, LPD3DXINCLUDE pInclude, LPCSTR pFunctionName, LPCSTR pProfile, DWORD Flags, LPD3DXBUFFER* ppShader, LPD3DXBUFFER* ppErrorMsgs, LPD3DXCONSTANTTABLE* ppConstantTable)
{
	typedef HRESULT (WINAPI *fn_t)(LPCSTR pSrcData, UINT SrcDataLen, CONST D3DXMACRO* pDefines, LPD3DXINCLUDE pInclude, LPCSTR pFunctionName, LPCSTR pProfile, DWORD Flags, LPD3DXBUFFER* ppShader, LPD3DXBUFFER* ppErrorMsgs, LPD3DXCONSTANTTABLE* ppConstantTable);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DXCompileShader])(pSrcData, SrcDataLen, pDefines, pInclude, pFunctionName, pProfile, Flags, ppShader, ppErrorMsgs, ppConstantTable);
}

HRESULT WINAPI D3DXLoadSurfaceFromSurface(LPDIRECT3DSURFACE9 pDestSurface, CONST PALETTEENTRY* pDestPalette, CONST RECT* pDestRect, LPDIRECT3DSURFACE9 pSrcSurface, CONST PALETTEENTRY* pSrcPalette, CONST RECT* pSrcRect, DWORD Filter, D3DCOLOR ColorKey)
{
	typedef HRESULT (WINAPI *fn_t)(LPDIRECT3DSURFACE9 pDestSurface, CONST PALETTEENTRY* pDestPalette, CONST RECT* pDestRect, LPDIRECT3DSURFACE9 pSrcSurface, CONST PALETTEENTRY* pSrcPalette, CONST RECT* pSrcRect, DWORD Filter, D3DCOLOR ColorKey);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DXLoadSurfaceFromSurface])(pDestSurface, pDestPalette, pDestRect, pSrcSurface, pSrcPalette, pSrcRect, Filter, ColorKey);
}

D3DXMATRIX* WINAPI D3DXMatrixMultiply(D3DXMATRIX *pOut, CONST D3DXMATRIX *pM1, CONST D3DXMATRIX *pM2)
{
	typedef D3DXMATRIX* (WINAPI *fn_t)(D3DXMATRIX *pOut, CONST D3DXMATRIX *pM1, CONST D3DXMATRIX *pM2);
	return ((fn_t)g_d3d9proxy[D3DPX_D3DXMatrixMultiply])(pOut, pM1, pM2);
}

void WINAPI Direct3DReclaimGrowableMemory(void* pStart, DWORD Size)
{
	typedef void (WINAPI *fn_t)(void* pStart, DWORD Size);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3DReclaimGrowableMemory])(pStart, Size);
}

HRESULT WINAPI Direct3D_CheckDepthStencilMatch(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat, D3DFORMAT DepthStencilFormat)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat, D3DFORMAT DepthStencilFormat);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_CheckDepthStencilMatch])(Adapter, DeviceType, AdapterFormat, RenderTargetFormat, DepthStencilFormat);
}

HRESULT WINAPI Direct3D_CheckDeviceFormat(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType, D3DFORMAT CheckFormat)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType, D3DFORMAT CheckFormat);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_CheckDeviceFormat])(Adapter, DeviceType, AdapterFormat, Usage, RType, CheckFormat);
}

HRESULT WINAPI Direct3D_CheckDeviceFormatConversion(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_CheckDeviceFormatConversion])(Adapter, DeviceType, SourceFormat, TargetFormat);
}

HRESULT WINAPI Direct3D_CheckDeviceMultiSampleType(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL Windowed, D3DMULTISAMPLE_TYPE MultiSampleType, DWORD* pQualityLevels)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL Windowed, D3DMULTISAMPLE_TYPE MultiSampleType, DWORD* pQualityLevels);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_CheckDeviceMultiSampleType])(Adapter, DeviceType, SurfaceFormat, Windowed, MultiSampleType, pQualityLevels);
}

HRESULT WINAPI Direct3D_CheckDeviceType(UINT Adapter, D3DDEVTYPE CheckType, D3DFORMAT DisplayFormat, D3DFORMAT BackBufferFormat, BOOL Windowed)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, D3DDEVTYPE CheckType, D3DFORMAT DisplayFormat, D3DFORMAT BackBufferFormat, BOOL Windowed);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_CheckDeviceType])(Adapter, CheckType, DisplayFormat, BackBufferFormat, Windowed);
}

HRESULT WINAPI Direct3D_CreateDevice(UINT Adapter, D3DDEVTYPE DeviceType, void *hUnusedFocusWindow, DWORD BehaviorFlags, D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDevice **ppReturnedDeviceInterface)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, D3DDEVTYPE DeviceType, void *hUnusedFocusWindow, DWORD BehaviorFlags, D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDevice **ppReturnedDeviceInterface);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_CreateDevice])(Adapter, DeviceType, hUnusedFocusWindow, BehaviorFlags, pPresentationParameters, ppReturnedDeviceInterface);
}

HRESULT WINAPI Direct3D_GetAdapterIdentifier(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER9 *pIdentifier)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER9 *pIdentifier);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_GetAdapterIdentifier])(Adapter, Flags, pIdentifier);
}

HRESULT WINAPI Direct3D_GetDeviceCaps(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps)
{
	typedef HRESULT (WINAPI *fn_t)(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_GetDeviceCaps])(Adapter, DeviceType, pCaps);
}

void WINAPI Direct3D_QueryGpuVersion(D3DGPUVERSION* pGpuVersion)
{
	typedef void (WINAPI *fn_t)(D3DGPUVERSION* pGpuVersion);
	return ((fn_t)g_d3d9proxy[D3DPX_Direct3D_QueryGpuVersion])(pGpuVersion);
}

VOID WINAPI XGEndianSwapMemory(VOID* pDestination, CONST VOID* pSource, XGENDIANTYPE SwapType, INT Stride, UINT Count)
{
	typedef VOID (WINAPI *fn_t)(VOID* pDestination, CONST VOID* pSource, XGENDIANTYPE SwapType, INT Stride, UINT Count);
	return ((fn_t)g_d3d9proxy[D3DPX_XGEndianSwapMemory])(pDestination, pSource, SwapType, Stride, Count);
}

VOID WINAPI XGGetTextureDesc(D3DBaseTexture* pTexture, UINT Level, XGTEXTURE_DESC* pDesc)
{
	typedef VOID (WINAPI *fn_t)(D3DBaseTexture* pTexture, UINT Level, XGTEXTURE_DESC* pDesc);
	return ((fn_t)g_d3d9proxy[D3DPX_XGGetTextureDesc])(pTexture, Level, pDesc);
}

VOID WINAPI XGOffsetResourceAddress(IDirect3DResource9* pResource, VOID* pBaseAddress)
{
	typedef VOID (WINAPI *fn_t)(IDirect3DResource9* pResource, VOID* pBaseAddress);
	return ((fn_t)g_d3d9proxy[D3DPX_XGOffsetResourceAddress])(pResource, pBaseAddress);
}

UINT WINAPI XGSetTextureHeader(UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, UINT BaseOffset, UINT MipOffset, UINT Pitch, IDirect3DTexture9* pTexture, UINT* pBaseSize, UINT* pMipSize)
{
	typedef UINT (WINAPI *fn_t)(UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, UINT BaseOffset, UINT MipOffset, UINT Pitch, IDirect3DTexture9* pTexture, UINT* pBaseSize, UINT* pMipSize);
	return ((fn_t)g_d3d9proxy[D3DPX_XGSetTextureHeader])(Width, Height, Levels, Usage, Format, Pool, BaseOffset, MipOffset, Pitch, pTexture, pBaseSize, pMipSize);
}

VOID WINAPI XGUntileSurface(VOID* pDestination, UINT RowPitch, CONST POINT* pPoint, CONST VOID* pSource, UINT Width, UINT Height, CONST RECT* pRect, UINT TexelPitch)
{
	typedef VOID (WINAPI *fn_t)(VOID* pDestination, UINT RowPitch, CONST POINT* pPoint, CONST VOID* pSource, UINT Width, UINT Height, CONST RECT* pRect, UINT TexelPitch);
	return ((fn_t)g_d3d9proxy[D3DPX_XGUntileSurface])(pDestination, RowPitch, pPoint, pSource, Width, Height, pRect, TexelPitch);
}

VOID WINAPI XGUntileTextureLevel(UINT Width, UINT Height, UINT Level, DWORD GpuFormat, DWORD Flags, VOID* pDestination, UINT RowPitch, CONST POINT* pPoint, CONST VOID* pSource, CONST RECT* pRect)
{
	typedef VOID (WINAPI *fn_t)(UINT Width, UINT Height, UINT Level, DWORD GpuFormat, DWORD Flags, VOID* pDestination, UINT RowPitch, CONST POINT* pPoint, CONST VOID* pSource, CONST RECT* pRect);
	return ((fn_t)g_d3d9proxy[D3DPX_XGUntileTextureLevel])(Width, Height, Level, GpuFormat, Flags, pDestination, RowPitch, pPoint, pSource, pRect);
}
