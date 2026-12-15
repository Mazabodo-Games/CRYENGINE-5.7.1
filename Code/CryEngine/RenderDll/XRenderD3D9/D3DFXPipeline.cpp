// Copyright 2004-2021 Crytek GmbH / Crytek Group. All rights reserved.

/*=============================================================================
   D3DFXPipeline.cpp : Direct3D specific FX shaders rendering pipeline.

   Revision history:
* Created by Honich Andrey

   =============================================================================*/

#include "StdAfx.h"
#include "D3DPostProcess.h"
#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IRenderNode.h>
#include <CryRenderer/RenderElements/CREWaterVolume.h>
#include "GraphicsPipeline/PlanarReflections/WaterVolumePlanarReflections/WaterVolumePlanarReflectionSelection.h"
#include "GraphicsPipeline/PlanarReflections/WaterVolumePlanarReflections/WaterVolumePlanarReflectionGeometry.h"
#include "GraphicsPipeline/PlanarReflections/WaterVolumePlanarReflections/WaterVolumePlanarReflectionSettings.h"
#include "GraphicsPipeline/PlanarReflections/WaterVolumePlanarReflections/WaterVolumePlanarReflectionTransitionRuntime.h"
#include "../Common/ReverseDepth.h"
#include "../Common/ComputeSkinningStorage.h"
#include "DeviceManager/DeviceObjects.h" // SInputLayout
#include "GraphicsPipeline/PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionPass.h"
#include "GraphicsPipeline/PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionBlur.h"
#include "GraphicsPipeline/PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionQuality.h"
#include "GraphicsPipeline/PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionSettings.h"
#include "GraphicsPipeline/PlanarReflections/PlanarReflectionClipPlane.h"
// Code Modification - Planar Reflection Independent Distance: Per-family distance helpers.
#include "GraphicsPipeline/PlanarReflections/PlanarReflectionViewDistance.h"
// End of Code Modification - Planar Reflection Independent Distance

#if defined(FEATURE_SVO_GI)
#include "D3D_SVO.h"
#endif

//====================================================================================

static int sTexLimitRes(uint32 nSrcsize, uint32 nDstSize)
{
	while (true)
	{
		if (nSrcsize > nDstSize)
			nSrcsize >>= 1;
		else
			break;
	}
	return nSrcsize;
}

static Matrix34 sMatrixLookAt(const Vec3& dir, const Vec3& up, float rollAngle = 0)
{
	Matrix34 M;
	// LookAt transform.
	Vec3 xAxis, yAxis, zAxis;
	Vec3 upVector = up;

	yAxis = -dir.GetNormalized();

	//if (zAxis.x == 0.0 && zAxis.z == 0) up.Set( -zAxis.y,0,0 ); else up.Set( 0,1.0f,0 );

	xAxis = upVector.Cross(yAxis).GetNormalized();
	zAxis = xAxis.Cross(yAxis).GetNormalized();

	// OpenGL kind of matrix.
	M(0, 0) = xAxis.x;
	M(0, 1) = yAxis.x;
	M(0, 2) = zAxis.x;
	M(0, 3) = 0;

	M(1, 0) = xAxis.y;
	M(1, 1) = yAxis.y;
	M(1, 2) = zAxis.y;
	M(1, 3) = 0;

	M(2, 0) = xAxis.z;
	M(2, 1) = yAxis.z;
	M(2, 2) = zAxis.z;
	M(2, 3) = 0;

	if (rollAngle != 0)
	{
		Matrix34 RollMtx;
		RollMtx.SetIdentity();

		float cossin[2];
		//   sincos_tpl(rollAngle, cossin);
		sincos_tpl(rollAngle, &cossin[1], &cossin[0]);

		RollMtx(0, 0) = cossin[0];
		RollMtx(0, 2) = -cossin[1];
		RollMtx(2, 0) = cossin[1];
		RollMtx(2, 2) = cossin[0];

		// Matrix multiply.
		M = RollMtx * M;
	}

	return M;
}

// Code Modification - Complete Planar Reflection Clip Plane: Build the oblique coefficients from the reflected camera and the reverse-depth projection that will actually consume them.
static Matrix44A BuildPlanarReflectionRenderViewMatrix(const CCamera& camera)
{
	Matrix34_tpl<f64> cameraMatrix = camera.GetMatrix();
	cameraMatrix.OrthonormalizeFast();

	Matrix44_tpl<f64> cameraMatrixTransposed = cameraMatrix.GetTransposed();
	Vec4_tpl<f64> row1 = cameraMatrixTransposed.GetRow4(1);
	cameraMatrixTransposed.SetRow4(1, cameraMatrixTransposed.GetRow4(2));
	cameraMatrixTransposed.SetRow4(2, Vec4_tpl<f64>(-row1.x, -row1.y, -row1.z, -row1.w));

	Matrix44_tpl<f64> viewMatrix;
	mathMatrixLookAtInverse(&viewMatrix, &cameraMatrixTransposed);
	return Matrix44A((Matrix44_tpl<f32>)viewMatrix);
}

static Matrix44A BuildPlanarReflectionRenderProjectionMatrix(const CCamera& camera)
{
	float left;
	float right;
	float bottom;
	float top;
	camera.GetAsymmetricFrustumParams(left, right, bottom, top);

	Matrix44A projectionMatrix;
	mathMatrixPerspectiveOffCenterReverseDepth(&projectionMatrix, left, right, bottom, top, camera.GetNearPlane(), camera.GetFarPlane());
	return projectionMatrix;
}

static bool BuildPlanarReflectionObliqueClipCoefficients(const CCamera& camera, const Plane& worldClipPlane, Plane& outClipCoefficients)
{
	const Matrix44A viewMatrix = BuildPlanarReflectionRenderViewMatrix(camera);
	const Matrix44A projectionMatrix = BuildPlanarReflectionRenderProjectionMatrix(camera);

	Plane viewClipPlane = TransformPlane2(viewMatrix.GetInverted(), worldClipPlane);
	if (viewClipPlane.d > 0.0f)
		viewClipPlane = -viewClipPlane;

	float left;
	float right;
	float bottom;
	float top;
	camera.GetAsymmetricFrustumParams(left, right, bottom, top);

	const float nearPlane = camera.GetNearPlane();
	const float farPlane = camera.GetFarPlane();
	const float farScale = farPlane / max(nearPlane, 0.001f);
	const Vec3 farCorners[4] =
	{
		Vec3(right * farScale, top * farScale, -farPlane),
		Vec3(left * farScale, top * farScale, -farPlane),
		Vec3(left * farScale, bottom * farScale, -farPlane),
		Vec3(right * farScale, bottom * farScale, -farPlane)
	};

	float maxPlaneDistance = 0.0f;
	for (int i = 0; i < CRY_ARRAY_COUNT(farCorners); ++i)
		maxPlaneDistance = max(maxPlaneDistance, viewClipPlane | farCorners[i]);

	if (maxPlaneDistance <= 0.001f)
		return false;

	const float clipScale = farPlane / maxPlaneDistance;
	Plane reverseDepthObliquePlane;
	reverseDepthObliquePlane.n = Vec3(0.0f, 0.0f, -1.0f) - viewClipPlane.n * clipScale;
	reverseDepthObliquePlane.d = -viewClipPlane.d * clipScale;

	outClipCoefficients = TransformPlane2(projectionMatrix.GetInverted(), reverseDepthObliquePlane);
	return true;
}

static bool ApplyPlanarReflectionClipPlane(CCamera& reflectionCamera, const Plane& worldPlane)
{
	const float normalLengthSq = worldPlane.n.GetLengthSquared();
	if (normalLengthSq < 1e-6f)
	{
		reflectionCamera.SetObliqueClipPlaneEnabled(false);
		return false;
	}

	const float normalLength = sqrt_tpl(normalLengthSq);
	Plane normalizedPlane;
	normalizedPlane.n = worldPlane.n / normalLength;
	normalizedPlane.d = worldPlane.d / normalLength;

	// The mirrored camera is on the rejected side; orient the plane so the world above the water remains visible.
	if (reflectionCamera.GetPosition().Dot(normalizedPlane.n) - normalizedPlane.d > 0.0f)
	{
		normalizedPlane.n = -normalizedPlane.n;
		normalizedPlane.d = -normalizedPlane.d;
	}

	Plane equationPlane;
	equationPlane.n = normalizedPlane.n;
	equationPlane.d = -normalizedPlane.d;

	Plane clipCoefficients;
	if (!BuildPlanarReflectionObliqueClipCoefficients(reflectionCamera, equationPlane, clipCoefficients))
	{
		reflectionCamera.SetObliqueClipPlaneEnabled(false);
		return false;
	}

	reflectionCamera.SetObliqueClipPlane(clipCoefficients);
	reflectionCamera.SetObliqueClipPlaneEnabled(true);
	return true;
}
// End of Code Modification - Complete Planar Reflection Clip Plane

// Code Modification - Water Reflections: Same dominant plane selection as the Planar mode, with its own hysteresis state, and no reflected view.
void CD3D9Renderer::SelectWaterVolumeRayTracePlane(const SRenderingPassInfo& passInfo)
{
	_smart_ptr<CRenderView> parent = passInfo.GetRenderView();
	const CCamera& source = passInfo.GetCamera();
	SRenderViewport viewport;
	viewport.width = source.GetViewSurfaceX();
	viewport.height = source.GetViewSurfaceZ();
	Plane selectedPlane;
	WaterVolumePlanarReflections::SDominantWaterVolumeSelectionDebugInfo selection = {};
	auto& state = m_waterVolumeRayTraceSelection;
	const bool hasCandidate = WaterVolumePlanarReflections::SelectDominantPlane(parent.get(), source, viewport,
		state.valid ? &state.plane : nullptr, state.candidateIndex, selectedPlane, &selection);
	state.valid = hasCandidate;

	Vec4 planeEquation(0.0f, 0.0f, 1.0f, 0.0f);
	if (hasCandidate)
	{
		state.plane = selectedPlane;
		state.candidateIndex = selection.candidateIndex;
		// The rays leave the side of the plane the camera is on (dot(n, p) = d convention of the selection).
		Plane facing = selectedPlane;
		if ((source.GetPosition() | facing.n) - facing.d < 0.0f)
		{
			facing.n = -facing.n;
			facing.d = -facing.d;
		}
		planeEquation = Vec4(facing.n.x, facing.n.y, facing.n.z, facing.d);
	}

	// Code Modification - Water Volume Trace Reflection Blur: The selected volume's own planar blur slider.
	const float blurScale = hasCandidate ? selection.reflectionBlurScale : 0.0f;
	ExecuteRenderThreadCommand([parent, planeEquation, hasCandidate, blurScale]()
	{
		parent->m_waterVolumeRayTracePlane = planeEquation;
		parent->m_bWaterVolumeRayTracePlane = hasCandidate;
		parent->m_waterVolumeRayTraceBlurScale = blurScale;
	}, ERenderCommandFlags::None);
	// End of Code Modification - Water Volume Trace Reflection Blur
}
// End of Code Modification - Water Reflections

// Code Modification - Water Volume Planar Reflections: Submit a 5.7 pipeline-owned recursive view of the selected surface.
void CD3D9Renderer::SubmitWaterVolumePlanarReflection(const SRenderingPassInfo& passInfo)
{
	_smart_ptr<CRenderView> parent = passInfo.GetRenderView();
	const CCamera& source = passInfo.GetCamera();
	const Vec3 cameraPosition = source.GetPosition();
	// Code Modification - Water Volume Planar Selection: Preserve the camera-ray and registered-volume modes from the reference.
	const SGraphicsPipelineKey parentKey = parent->GetGraphicsPipeline()->GetKey();
	auto& schedule = m_waterVolumePlanarSchedules[parentKey];
	SRenderViewport viewport;
	viewport.width = source.GetViewSurfaceX();
	viewport.height = source.GetViewSurfaceZ();
	Plane selectedPlane;
	WaterVolumePlanarReflections::SDominantWaterVolumeSelectionDebugInfo selection = {};
	const float time = gEnv->pTimer->GetAsyncCurTime();
	const int selectionMode = WaterVolumePlanarReflections::GetSelectionMode();
	const bool hasCandidate = WaterVolumePlanarReflections::SelectDominantPlane(parent.get(), source, viewport,
		schedule.capture ? &schedule.plane : nullptr, schedule.candidateIndex, selectedPlane, &selection);
	const auto transition = hasCandidate
		? WaterVolumePlanarReflections::UpdateTransitionState(schedule.transition, selectedPlane, selection, selectionMode, time)
		: WaterVolumePlanarReflections::UpdateTransitionStateWithoutVisibleCandidate(schedule.transition, selectionMode, time);
	if (!transition.shouldContinue)
		return;

	const float blend = clamp_tpl(transition.planarBlend, 0.0f, 1.0f);
	const bool activeIsCandidate = hasCandidate && WaterVolumePlanarReflections::IsSameSelectionOwner(
		transition.activePlane, transition.activeCandidateIndex, selectedPlane, selection.candidateIndex);
	const float blur = activeIsCandidate ? selection.reflectionBlurScale : schedule.blurScale;
	selectedPlane = transition.activePlane;
	// End of Code Modification - Water Volume Planar Selection

	CCamera mirrored = source;
	const float scale = clamp_tpl(CV_r_watervolumeplanarreflection_resolution_scale, 0.25f, 1.0f);
	const int width = max(16, int(source.GetViewSurfaceX() * scale));
	const int height = max(16, int(source.GetViewSurfaceZ() * scale));
	// Code Modification - Water Volume Planar Camera: Reuse the reference camera construction and convert the plane to the destination convention.
	// Code Modification - Planar Reflection Independent Distance: The water-volume far plane has its own control.
	const auto reflectedCamera = WaterVolumePlanarReflections::BuildMirroredCamera(mirrored, selectedPlane, width, height,
		PlanarReflections::GetReflectionFarPlane(CV_r_watervolumeplanarreflection_max_view_distance, gEnv->p3DEngine->GetMaxViewDistance()),
		WaterVolumePlanarReflections::GetCameraOffsetScale());
	// End of Code Modification - Planar Reflection Independent Distance
	const Plane plane(reflectedCamera.reflectionPlane.n, -reflectedCamera.reflectionPlane.d);
	// End of Code Modification - Water Volume Planar Camera
	const int clipMode = CV_r_watervolumeplanarreflection_clip_plane;
	const float clipDepth = CV_r_watervolumeplanarreflection_clip_plane_depth;
	const int quality = clamp_tpl(CV_r_watervolumeplanarreflection_quality, 0, 2);
	// Code Modification - Planar Reflection Clip Plane Depth: Build the below-surface plane once
	// and use it for BOTH the oblique camera and the per-fragment GBuffer rejection, so the two
	// cannot disagree. Its convention is dot(n, p) - d, already oriented to keep the half-space
	// opposite the reflected camera, and it carries the clip-depth bias. Publishing the raw
	// reflection plane instead cut far more of the reflection than the camera did.
	Vec4 fragmentClipPlane(0.0f, 0.0f, 0.0f, 0.0f);
	if (clipMode > 0)
		{
		const Plane belowSurface = PlanarReflections::BuildBelowSurfaceClipPlane(reflectedCamera.reflectionPlane, mirrored, clipDepth).clipPlane;
		fragmentClipPlane = Vec4(belowSurface.n.x, belowSurface.n.y, belowSurface.n.z, belowSurface.d);
		// Code Modification - Water Volume Reflection Clipping: The clip helper takes signed height and converts it to a plane equation internally.
		WaterVolumePlanarReflections::ApplyClipPlane(mirrored, belowSurface);
		// End of Code Modification - Water Volume Reflection Clipping
	}
	// End of Code Modification - Planar Reflection Clip Plane Depth

	// Code Modification - Water Volume Planar Policy: Extended captures opt into the reflected lighting resources without sharing the ocean policy.
	const bool extended = GetWaterVolumePlanarReflectionLevel() >= 2; // Code Modification - Water Reflections: Extended policy now has its own switch.
	auto viewFlags = SRenderViewInfo::eFlags_DrawToTexure | SRenderViewInfo::eFlags_WaterVolumePlanarReflection;
	// Code Modification - Water Volume Planar Reflection Shadows: Require the water-volume switch too.
	if (quality > 0 && // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
	   (extended || quality >= 2 || CV_r_watervolumeplanarreflection_shadows > 0 || // Planar Reflection Shadow Switches: water-volume switch only.
	    CV_r_watervolumeplanarreflection_scene_probes > 0 || CV_r_watervolumeplanarreflection_light_entities > 0 ||
	    CV_r_watervolumeplanarreflection_svogi > 0 || (CV_r_watervolumeplanarreflection_ssdo > 0 && CV_r_ssdo > 0)))
		viewFlags |= SRenderViewInfo::eFlags_RecursiveReflectionLighting;
	// End of Code Modification - Water Volume Planar Policy

	// Code Modification - Water Volume Planar Scheduling: Refresh on resource, plane or mode changes even when reuse is enabled.
	const int frame = parent->GetFrameId();
	const int rate = clamp_tpl(CV_r_watervolumeplanarreflection_update_rate, 0, 120);
	const bool stable = CV_r_watervolumeplanarreflection_update_rate_mode > 0;
	const float distance = clamp_tpl(CV_r_watervolumeplanarreflection_update_max_camera_distance, 0.0f, 10.0f);
	const float angle = DEG2RAD(clamp_tpl(CV_r_watervolumeplanarreflection_update_max_camera_angle, 0.0f, 45.0f));
	const bool cameraChanged = !stable &&
		((distance > 0.0f && (cameraPosition - schedule.cameraPosition).GetLengthSquared() > sqr(distance)) ||
		 (angle > 0.0f && source.GetViewdir().Dot(schedule.cameraDirection) < cos_tpl(angle)));
	const int elapsedFrames = frame - schedule.captureFrame;
	const float elapsedTime = time - schedule.captureTime;
	const bool cadenceElapsed = rate <= 1 || elapsedFrames < 0 || elapsedTime < 0.0f ||
		(rate < 10 ? elapsedFrames >= rate : elapsedTime >= 1.0f / rate);
	const Vec4 planeEquation(plane.n.x, plane.n.y, plane.n.z, plane.d);
	// Code Modification - Water Reflections: Quality presets were removed, so only the original reuse conditions remain.
	if (schedule.capture && !cadenceElapsed && !cameraChanged && selectionMode > 0 && transition.transitionPhase == WaterVolumePlanarReflections::eTransitionPhase_Stable &&
		schedule.captureMode == GetWaterVolumePlanarReflectionLevel() && schedule.quality == quality &&
		schedule.candidateIndex == transition.activeCandidateIndex && fabs_tpl(schedule.blurScale - blur) < 0.001f &&
		schedule.clipMode == clipMode && fabs_tpl(schedule.clipDepth - clipDepth) < 0.0001f &&
		fabs_tpl(source.GetFov() - schedule.fov) < 0.0001f &&
		schedule.capture->texture->GetWidth() == width && schedule.capture->texture->GetHeight() == height &&
		(selectedPlane.n - schedule.plane.n).GetLengthSquared() < 0.000001f && fabs_tpl(selectedPlane.d - schedule.plane.d) < 0.01f)
	{
		auto capture = schedule.capture;
		// Code Modification - Water Volume Planar Reprojection: A reused capture is always sampled through the projection that
		// rendered it. The current mirrored camera's projection on the old image made the reflection turn with the view while
		// the mouse moved and snap back on the next capture; the capture's own projection keeps it fixed to the world, and the
		// angle and distance thresholds above still force a new capture before the image runs out at the screen edge.
		ExecuteRenderThreadCommand([parent, capture, planeEquation, blend]()
		{
			parent->m_waterVolumePlanarViewProjection = capture->viewProjection;
			parent->m_waterVolumePlanarPlane = planeEquation;
			parent->m_waterVolumePlanarBlend = blend;
			parent->m_waterVolumePlanarTarget = capture->texture;
		}, ERenderCommandFlags::None);
		// End of Code Modification - Water Volume Planar Reprojection
		return;
	}
	// End of Code Modification - Water Volume Planar Scheduling

	// Code Modification - Water Volume Planar Target Lifetime: Keep the attachments stable
	// across captures. GetOrCreateRenderTarget can recreate the backing device texture even
	// when its name already exists, while queued views still reference that texture.
	_smart_ptr<CTexture> target = schedule.capture ? schedule.capture->texture : nullptr;
	const auto matchesSize = [width, height](CTexture* texture)
	{
		return CTexture::IsTextureExist(texture) && texture->GetWidth() == width && texture->GetHeight() == height;
	};
	// Code Modification - Water Reflection Smoothness Blur: The capture keeps a mip chain while the surface blurs it by smoothness.
	// The flag is fixed at creation, so a toggle of the switch recreates the colour target under another name.
	const bool bWantPlanarMips = CRenderer::CV_r_watervolumereflections_smoothness_blur > 0;
	if (CTexture::IsTextureExist(target) && (target->GetNumMips() > 1) != bWantPlanarMips)
		target = nullptr;
	// End of Code Modification - Water Reflection Smoothness Blur
	if (!matchesSize(target) || !matchesSize(schedule.depthTarget))
	{
		// Texture creation may be queued from the main thread. Complete it on the
		// render thread before checking the attachments or submitting a view.
		ExecuteRenderThreadCommand([&]()
		{
			stack_string name;
			name.Format("$WaterVolumePlanarReflection_%u_%dx%d", parentKey.key, width, height);
			// Code Modification - Water Reflection Smoothness Blur: With mips the surface blurs the capture by smoothness; without,
			// it samples only mip zero as before.
			if (!matchesSize(target))
			{
				stack_string colorName = name;
				if (bWantPlanarMips)
					colorName.append("_Mips");
				target = CTexture::GetOrCreateRenderTargetPtr(colorName.c_str(), width, height, Clr_Transparent,
					eTT_2D, (bWantPlanarMips ? FT_FORCE_MIPS : FT_NOMIPS) | FT_STATE_CLAMP | FT_DONT_STREAM, eTF_R16G16B16A16F);
			}
			// End of Code Modification - Water Reflection Smoothness Blur

			name.append("_Depth");
			if (!matchesSize(schedule.depthTarget))
				schedule.depthTarget = CTexture::GetOrCreateDepthStencilPtr(name.c_str(), width, height, Clr_Empty,
					eTT_2D, FT_NOMIPS, CRendererResources::GetDepthFormat());
		}, ERenderCommandFlags::FlushAndWait);
	}
	if (!matchesSize(target) || !matchesSize(schedule.depthTarget))
		return;
	// End of Code Modification - Water Volume Planar Target Lifetime

	SGraphicsPipelineDescription description;
	description.type = EGraphicsPipelineType::Minimum;
	// Code Modification - Water Volume Planar Policy: Match the destination minimum pipeline and the volume-specific traversal controls.
	description.shaderFlags = SHDF_ALLOWHDR | SHDF_NO_DRAWNEAR | SHDF_FORWARD_MINIMAL | SHDF_ALLOW_SKY |
	                          SHDF_SECONDARY_VIEWPORT | SHDF_PLANAR_REFLECTION | SHDF_WATER_VOLUME_PLANAR_REFLECTION;
	uint32 passFlags = SRenderingPassInfo::CLOUDS;
	if (quality >= 1 && EF_GetRenderQuality())
		passFlags |= SRenderingPassInfo::TERRAIN | SRenderingPassInfo::TERRAIN_DETAIL_MATERIALS;
	if (quality >= 2)
		passFlags |= SRenderingPassInfo::STATIC_OBJECTS | SRenderingPassInfo::ENTITIES | SRenderingPassInfo::DECALS;
	if (CV_r_watervolumeplanarreflection_particles > 0)
		passFlags |= SRenderingPassInfo::PARTICLES;
	// Code Modification - Water Volume Planar Reflection Shadows: Require the water-volume switch too.
	// Code Modification - Planar Reflection Shadows: SHADOWS now makes the 3D engine build the reflected sun cascades,
	// so the sky-only geometry level (quality 0), which never receives them, no longer requests it.
	if (CV_r_watervolumeplanarreflection_shadows > 0 && quality > 0)
	// End of Code Modification - Planar Reflection Shadows
		passFlags |= SRenderingPassInfo::SHADOWS;
	// End of Code Modification - Water Volume Planar Reflection Shadows
	// End of Code Modification - Water Volume Planar Policy
	if (m_waterVolumePlanarPipelineKey == SGraphicsPipelineKey::InvalidGraphicsPipelineKey)
		m_waterVolumePlanarPipelineKey = CreateGraphicsPipeline(description);

	// Code Modification - Planar Reflection Independent Distance: The recursive zoom (object
	// distance and LOD) uses the water-volume ratio when set, instead of the global one.
	const auto recursive = [&]()
	{
		PlanarReflections::CScopedRecursionViewDistRatio viewDistRatio(CV_r_watervolumeplanarreflection_view_dist_ratio);
		return SRenderingPassInfo::CreateRecursivePassRenderingInfo(m_waterVolumePlanarPipelineKey, mirrored, passFlags);
	}();
	// End of Code Modification - Planar Reflection Independent Distance
	_smart_ptr<CRenderView> view = recursive.GetRenderView();
	view->SetViewFlags(viewFlags);
	view->m_planarReflectionBlurPlane = Vec4(selectedPlane.n.x, selectedPlane.n.y, selectedPlane.n.z, selectedPlane.d);
	view->m_planarReflectionBlurScale = blur;
	auto output = std::make_shared<CRenderOutput>(target.get(), schedule.depthTarget.get(),
		FRT_CLEAR_COLOR | FRT_CLEAR_DEPTH | FRT_CLEAR_STENCIL, Clr_Transparent, Clr_FarPlane_Rev.r);
	view->AssignRenderOutput(output);
	view->SetSkinningDataPools(GetSkinningDataPools());
	view->SetCameras(&mirrored, 1);
	view->SetPreviousFrameCameras(&mirrored, 1);
	ExecuteRenderThreadCommand([view, output]()
	{
		output->BeginRendering(view.get());
		// Code Modification - Water Volume Planar View Lifetime: Keep the pipeline
		// attachments in place between captures unless the output resolution changes.
		const auto pipeline = view->GetGraphicsPipeline();
		const auto current = pipeline->GetRenderResolution();
		const auto requested = output->GetOutputResolution();
		if (current.x != requested.x || current.y != requested.y)
			pipeline->Resize(requested.x, requested.y);
		// End of Code Modification - Water Volume Planar View Lifetime
	}, ERenderCommandFlags::None);

	auto capture = std::make_shared<SWaterVolumePlanarCapture>();
	capture->texture = target;
	schedule.capture = capture;
	schedule.plane = selectedPlane;
	schedule.cameraPosition = cameraPosition;
	schedule.cameraDirection = source.GetViewdir();
	schedule.captureFrame = frame;
	schedule.captureTime = time;
	schedule.captureMode = GetWaterVolumePlanarReflectionLevel(); // Code Modification - Water Reflections: Former planar level from mode + extended switch.
	schedule.quality = quality;
	schedule.candidateIndex = transition.activeCandidateIndex;
	schedule.blurScale = blur;
	schedule.clipMode = clipMode;
	schedule.clipDepth = clipDepth;
	schedule.fov = source.GetFov();

	// Code Modification - Planar Reflection Geometry Clipping: Publish the water plane on the
	// RECURSIVE view before the world is rendered into it. The plane was only ever written to
	// the parent view, and then only after RenderWorld, so the GBuffer pass that actually
	// rasterises the reflection had no plane to clip against. The oblique projection alone
	// leaves part of any geometry crossing the surface, and that remainder keeps writing depth,
	// normals and albedo, which voxel GI and ambient occlusion then read as if it were visible.
	// Code Modification - Planar Reflection Clip Plane Depth: Publish the SAME below-surface
	// plane the oblique camera uses on the RECURSIVE view, before the world is rendered into it.
	// It was only ever written to the parent view, and only after RenderWorld, so the pass that
	// rasterises the reflection had no plane at all.
	view->m_waterVolumePlanarPlane = fragmentClipPlane;
	// End of Code Modification - Planar Reflection Clip Plane Depth

	gEnv->p3DEngine->RenderWorld(description.shaderFlags, recursive, __FUNCTION__);
	ExecuteRenderThreadCommand([view, output, parent, capture, planeEquation, blend]()
	{
		const auto& info = view->GetViewInfo(CCamera::eEye_Left);
		capture->viewProjection = info.cameraProjMatrix.GetTransposed();
		parent->m_waterVolumePlanarViewProjection = capture->viewProjection;
		parent->m_waterVolumePlanarPlane = planeEquation;
		parent->m_waterVolumePlanarBlend = blend;
		parent->m_waterVolumePlanarTarget = capture->texture;
		output->EndRendering(view.get());
		// Code Modification - Water Volume Planar View Lifetime: The render-view pool
		// can reclaim this view when the queued command releases its last reference.
		view->GetGraphicsPipeline()->SetCurrentRenderView(nullptr);
		// End of Code Modification - Water Volume Planar View Lifetime
	}, ERenderCommandFlags::None);
}
// End of Code Modification - Water Volume Planar Reflections

bool CD3D9Renderer::FX_DrawToRenderTarget(
	CShader* pShader,
	CShaderResources* pRes,
	CRenderObject* pObj,
	SShaderTechnique* pTech,
	SHRenderTarget* pRT,
	int nPreprType,
	CRenderElement* pRE,
	const SRenderingPassInfo& passInfo)
{
	if (!pRT)
		return false;


	//int nThreadList = m_pRT->GetThreadList();

	uint32 nPrFlags = pRT->m_nFlags;
	if (nPrFlags & FRT_RENDTYPE_CURSCENE)
		return false;

	CTexture* Tex           = pRT->m_pTarget;
	SEnvTexture* pEnvTex    = NULL;

	if (nPreprType == SPRID_SCANTEX)
	{
		nPrFlags     |= FRT_CAMERA_REFLECTED_PLANE;
		pRT->m_nFlags = nPrFlags;
	}

	if (nPrFlags & FRT_RENDTYPE_CURSCENE)
		return false;

	uint32 nWidth  = pRT->m_nWidth;
	uint32 nHeight = pRT->m_nHeight;
	// Code Modification - Ocean Planar Reflection Resolution: Identify the ocean target before the pooled texture chooses its dimensions.
	const bool bOceanPlanarReflectionTarget = (nPrFlags & FRT_CAMERA_REFLECTED_WATERPLANE) != 0;
	// Code Modification - Ocean Planar Reflection Toggle: Skip the recursive capture and its target allocation when the water shader uses the fallback.
	if (bOceanPlanarReflectionTarget && !OceanPlanarReflections::IsEnabled())
	{
		m_oceanPlanarUpdateInfo = {};
		m_oceanPlanarUpdateRequired = true;
		return true;
	}
	// End of Code Modification - Ocean Planar Reflection Toggle
	// End of Code Modification - Ocean Planar Reflection Resolution

	// Code Modification - Planar Render Target Lifetime: Queued recursive outputs borrow the dynamic texture.
	// Drain those views before replacing their target on a resize or format change.
	const auto releasePreviousTarget = [this](SDynTexture*& target)
	{
		if (target)
		{
			m_pRT->FlushAndWait();
			SAFE_DELETE(target);
		}
	};
	// End of Code Modification - Planar Render Target Lifetime

	if (pRT->m_nIDInPool >= 0)
	{
		assert((int)CRendererResources::s_CustomRT_2D.Num() > pRT->m_nIDInPool);
		if ((int)CRendererResources::s_CustomRT_2D.Num() <= pRT->m_nIDInPool)
			return false;
		pEnvTex = &CRendererResources::s_CustomRT_2D[pRT->m_nIDInPool];

		// Very hi specs render reflections at half res - lower specs (and consoles) at quarter res
		float fSizeScale = (CV_r_waterreflections_quality == 5) ? 0.5f : 0.25f;
		// Code Modification - Ocean Planar Reflection Resolution: The dedicated CVar is a direct viewport scale and must resize an already allocated pooled target.
		if (bOceanPlanarReflectionTarget)
		{
			const float configuredScale = CRenderer::CV_r_oceanplanarreflection_resolution_scale;
			fSizeScale = configuredScale > 1.0f
				? clamp_tpl(configuredScale * 0.25f, 0.0f, 1.0f)
				: clamp_tpl(configuredScale, 0.0f, 1.0f);
		}

		if (bOceanPlanarReflectionTarget || nWidth == -1)
			nWidth = uint32(sTexLimitRes(CRendererResources::s_renderWidth, uint32(CRendererResources::s_resourceWidth)) * fSizeScale);
		if (bOceanPlanarReflectionTarget || nHeight == -1)
			nHeight = uint32(sTexLimitRes(CRendererResources::s_renderHeight, uint32(CRendererResources::s_resourceHeight)) * fSizeScale);
		nWidth = max(1u, nWidth);
		nHeight = max(1u, nHeight);
		// End of Code Modification - Ocean Planar Reflection Resolution

		ETEX_Format eTF = pRT->m_eTF;
		if (!pEnvTex->m_pTex || pEnvTex->m_pTex->GetFormat() != eTF || pEnvTex->m_pTex->m_nWidth != nWidth || pEnvTex->m_pTex->m_nHeight != nHeight)
		{
			// Code Modification - Ocean Planar Reflection Resolution: Reallocate stale pooled dimensions so live CVar and viewport changes take effect.
			if (bOceanPlanarReflectionTarget)
				m_oceanPlanarUpdateRequired = true;
			releasePreviousTarget(pEnvTex->m_pTex);
			// End of Code Modification - Ocean Planar Reflection Resolution
			char name[128];
			// Code Modification - Ocean Planar Reflection Debug Target: Give the active ocean capture a unique filterable name so unrelated environment-pool allocations do not look like failed planar passes.
			if (bOceanPlanarReflectionTarget)
			{
				// Code Modification - Ocean Planar Reflection Debug Target: Preserve the legacy RT_ENV_2D substring so broad console filters keep finding the active ocean capture.
				cry_sprintf(name, "$RT_ENV_2D_OCEAN_%d", m_TexGenID++);
				// End of Code Modification - Ocean Planar Reflection Debug Target
			}
			else
			{
				cry_sprintf(name, "$RT_ENV_2D_%d", m_TexGenID++);
			}
			// End of Code Modification - Ocean Planar Reflection Debug Target
			int flags = FT_NOMIPS | FT_STATE_CLAMP | FT_DONT_STREAM | FT_USAGE_RENDERTARGET;
			pEnvTex->m_pTex = new SDynTexture(nWidth, nHeight, Clr_Transparent, eTF, eTT_2D, flags, name);
			pEnvTex->m_pTex->Update(nWidth, nHeight);
			pRT->m_nWidth = nWidth;
			pRT->m_nHeight = nHeight;
			pRT->m_pTarget = pEnvTex->m_pTex->m_pTexture;
		}

		CRY_ASSERT(nWidth  > 0 && nWidth  <= CRendererResources::s_resourceWidth);
		CRY_ASSERT(nHeight > 0 && nHeight <= CRendererResources::s_resourceHeight);

		Tex = pEnvTex->m_pTex->m_pTexture;
	}
	else if (Tex)
	{
		if (Tex->GetCustomID() == TO_RT_2D)
		{
			bool bReflect = false;
			if (nPrFlags & (FRT_CAMERA_REFLECTED_PLANE | FRT_CAMERA_REFLECTED_WATERPLANE))
				bReflect = true;
			Matrix33 orientation = Matrix33(passInfo.GetCamera().GetMatrix());
			Ang3 Angs            = CCamera::CreateAnglesYPR(orientation);
			Vec3 Pos             = passInfo.GetCamera().GetPosition();
			bool bNeedUpdate     = false;
			pEnvTex = CRendererResources::FindSuitableEnvTex(Pos, Angs, false, -1, false, pShader, pRes, pObj, bReflect, pRE, &bNeedUpdate, &passInfo);

			if (!bNeedUpdate)
			{
				if (!pEnvTex)
					return false;
				if (pEnvTex->m_pTex && pEnvTex->m_pTex->m_pTexture)
					return true;
			}

			switch (CRenderer::CV_r_envtexresolution)
			{
			case 0:
				nWidth = 64;
				break;
			case 1:
				nWidth = 128;
				break;
			case 2:
			default:
				nWidth = 256;
				break;
			case 3:
				nWidth = 512;
				break;
			}
			nHeight = nWidth;
			if (!pEnvTex || !pEnvTex->m_pTex)
				return false;
			if (!pEnvTex->m_pTex->m_pTexture)
			{
				pEnvTex->m_pTex->Update(nWidth, nHeight);
			}
			Tex = pEnvTex->m_pTex->m_pTexture;
		}
	}

	// Texture might take a couple of frames to be accessible
	if (!Tex)
		return false;

	if (m_pRT->IsRenderThread() && Tex && Tex->IsLocked())
		return true;

	bool bMGPUAllowNextUpdate = (!(gRenDev->RT_GetCurrGpuID())) && (CRenderer::CV_r_waterreflections_mgpu);

	// always allow for non-mgpu
	if (gRenDev->GetActiveGPUCount() == 1 || !CRenderer::CV_r_waterreflections_mgpu)
		bMGPUAllowNextUpdate = true;

	ETEX_Format eTF = pRT->m_eTF;
	if (pEnvTex && (!pEnvTex->m_pTex || pEnvTex->m_pTex->GetFormat() != eTF))
	{
		releasePreviousTarget(pEnvTex->m_pTex);
		char name[128];
		cry_sprintf(name, "$RT_2D_%d", m_TexGenID++);
		int flags = FT_NOMIPS | FT_STATE_CLAMP | FT_DONT_STREAM;
		pEnvTex->m_pTex = new SDynTexture(nWidth, nHeight, Clr_Transparent, eTF, eTT_2D, flags, name);
		assert(nWidth > 0 && nWidth <= m_d3dsdBackBuffer.Width);
		assert(nHeight > 0 && nHeight <= m_d3dsdBackBuffer.Height);
		pEnvTex->m_pTex->Update(nWidth, nHeight);
	}

	bool bEnableAnisotropicBlur = true;
	switch (pRT->m_eUpdateType)
	{
	case eRTUpdate_WaterReflect:
		{
			// Code Modification - Ocean Planar Reflection Scheduling: Keep ocean reuse independent of legacy water targets.
			auto& updateInfo = bOceanPlanarReflectionTarget ? m_oceanPlanarUpdateInfo : m_waterUpdateInfo;
			// End of Code Modification - Ocean Planar Reflection Scheduling
			bool bSkip = false;
			// Code Modification - Ocean Planar Reflection Startup: Only the legacy capture waits for the old target warm-up.
			if (!bOceanPlanarReflectionTarget && updateInfo.m_nLastWaterFrameID < 100)
			{
				updateInfo.m_nLastWaterFrameID++;
				bSkip = true;
			}
			if (bSkip || (!bOceanPlanarReflectionTarget && !CRenderer::CV_r_waterreflections))
			// End of Code Modification - Ocean Planar Reflection Startup
			{
				assert(pEnvTex != NULL);
				if (pEnvTex && pEnvTex->m_pTex && pEnvTex->m_pTex->m_pTexture)
				{
					pEnvTex->m_pTex->m_pTexture->Clear(Clr_Empty);
				}

				return true;
			}

			if ((!bOceanPlanarReflectionTarget || !m_oceanPlanarUpdateRequired) &&
			    updateInfo.m_nLastWaterFrameID == gRenDev->GetMainFrameID())
			{
				// water reflection already created this frame, share it
				return true;
			}

			I3DEngine* eng = (I3DEngine*)gEnv->p3DEngine;
			int nVisibleWaterPixelsCount = eng->GetOceanVisiblePixelsCount() / 2;          // bug in occlusion query returns 2x more
			int nPixRatioThreshold = (int)(CRendererResources::s_renderArea* CRenderer::CV_r_waterreflections_min_visible_pixels_update);

			static int nVisWaterPixCountPrev = nVisibleWaterPixelsCount;
			if (CRenderer::CV_r_waterreflections_mgpu)
			{
				nVisWaterPixCountPrev = bMGPUAllowNextUpdate ? nVisibleWaterPixelsCount : nVisWaterPixCountPrev;
			}
			else
				nVisWaterPixCountPrev = nVisibleWaterPixelsCount;

			float fUpdateFactorMul = 1.0f;
			float fUpdateDistanceMul = 1.0f;
			if (nVisWaterPixCountPrev < nPixRatioThreshold / 4)
			{
				bEnableAnisotropicBlur = false;
				fUpdateFactorMul = CV_r_waterreflections_minvis_updatefactormul * 10.0f;
				fUpdateDistanceMul = CV_r_waterreflections_minvis_updatedistancemul * 5.0f;
			}
			else if (nVisWaterPixCountPrev < nPixRatioThreshold)
			{
				fUpdateFactorMul = CV_r_waterreflections_minvis_updatefactormul;
				fUpdateDistanceMul = CV_r_waterreflections_minvis_updatedistancemul;
			}

			float fMGPUScale = CRenderer::CV_r_waterreflections_mgpu ? (1.0f / (float) gRenDev->GetActiveGPUCount()) : 1.0f;
			float fWaterUpdateFactor = CV_r_waterupdateFactor * fUpdateFactorMul * fMGPUScale;
			float fWaterUpdateDistance = CV_r_waterupdateDistance * fUpdateDistanceMul * fMGPUScale;

			float fTimeUpd = min(0.3f, eng->GetDistanceToSectorWithWater());
			fTimeUpd *= fWaterUpdateFactor;
			//if (fTimeUpd > 1.0f)
			//fTimeUpd = 1.0f;

			Vec3 camView = -passInfo.GetCamera().GetRenderVectorZ();
			Vec3 camUp = passInfo.GetCamera().GetRenderVectorY();

			updateInfo.m_nLastWaterFrameID = gRenDev->GetMainFrameID();

			CTimeValue animTime = GetAnimationTime();

			Vec3 camPos = passInfo.GetCamera().GetPosition();
			float fDistCam = (camPos - updateInfo.m_LastWaterPosUpdate).GetLength();
			float fDotView = camView * updateInfo.m_LastWaterViewdirUpdate;
			// Code Modification - Ocean Planar Reflection Update: Camera roll/pitch changes also invalidate the mirrored capture.
			float fDotUp = camUp * updateInfo.m_LastWaterUpdirUpdate;
			// End of Code Modification - Ocean Planar Reflection Update
			float fFOV = passInfo.GetCamera().GetFov();
			if (updateInfo.m_fLastWaterUpdate - 1.0f > animTime.GetSeconds())
				updateInfo.m_fLastWaterUpdate = animTime.GetSeconds();

			const float fMaxFovDiff = 0.1f;     // no exact test to prevent slowly changing fov causing per frame water reflection updates

			static bool bUpdateReflection = true;
			if (bMGPUAllowNextUpdate)
			{
				// Code Modification - Ocean Planar Reflection Update: Honor the dedicated frame/frequency cap and movement thresholds instead of silently using legacy water timing.
				if (bOceanPlanarReflectionTarget)
				{
					const int oceanUpdateRate = clamp_tpl(
						int(CRenderer::CV_r_oceanplanarreflection_update_rate * fUpdateFactorMul + 0.5f),
						1,
						120);
					const int frameID = gRenDev->GetMainFrameID();
					const float oceanCameraDistance = clamp_tpl(CRenderer::CV_r_oceanplanarreflection_update_max_camera_distance, 0.0f, 10.0f) * fUpdateDistanceMul;
					const float oceanCameraAngle = DEG2RAD(clamp_tpl(CRenderer::CV_r_oceanplanarreflection_update_max_camera_angle, 0.0f, 45.0f));

					if (oceanUpdateRate <= 1)
						bUpdateReflection = true;
					else if (oceanUpdateRate < 10)
						bUpdateReflection = (frameID % oceanUpdateRate) == 0;
					else
						bUpdateReflection = animTime.GetSeconds() - updateInfo.m_fLastWaterUpdate >= (1.0f / oceanUpdateRate);

					bUpdateReflection = bUpdateReflection || m_oceanPlanarUpdateRequired || updateInfo.m_fLastWaterUpdate <= 0.0f;
					if (CV_r_oceanplanarreflection_update_rate_mode <= 0 && oceanCameraDistance > 0.0f)
						bUpdateReflection = bUpdateReflection || fDistCam > oceanCameraDistance;
					if (CV_r_oceanplanarreflection_update_rate_mode <= 0 && oceanCameraAngle > 0.0f)
					{
						const float oceanCameraDot = cos_tpl(oceanCameraAngle);
						bUpdateReflection = bUpdateReflection || fDotView < oceanCameraDot || fDotUp < oceanCameraDot ||
							fabs(fFOV - updateInfo.m_fLastWaterFOVUpdate) > oceanCameraAngle;
					}
				}
				else
				{
					bUpdateReflection = animTime.GetSeconds() - updateInfo.m_fLastWaterUpdate >= fTimeUpd || fDistCam > fWaterUpdateDistance;
					bUpdateReflection = bUpdateReflection || fDotView < 0.9f || fabs(fFOV - updateInfo.m_fLastWaterFOVUpdate) > fMaxFovDiff;
				}
				// End of Code Modification - Ocean Planar Reflection Update
			}

			if (bUpdateReflection && bMGPUAllowNextUpdate)
			{
				if (bOceanPlanarReflectionTarget)
					m_oceanPlanarUpdateRequired = false;
				updateInfo.m_fLastWaterUpdate = animTime.GetSeconds();
				updateInfo.m_LastWaterViewdirUpdate = camView;
				updateInfo.m_LastWaterUpdirUpdate = camUp;
				updateInfo.m_fLastWaterFOVUpdate = fFOV;
				updateInfo.m_LastWaterPosUpdate = camPos;
				assert(pEnvTex != NULL);
				if (pEnvTex)
				{
					pEnvTex->m_pTex->ResetUpdateMask();
				}
			}
			else if (!bUpdateReflection)
			{
				assert(pEnvTex != NULL);
				PREFAST_ASSUME(pEnvTex != NULL);
				if (pEnvTex && pEnvTex->m_pTex && pEnvTex->m_pTex->IsValid())
				{
					return true;
				}
			}

			assert(pEnvTex != NULL);
			PREFAST_ASSUME(pEnvTex != NULL);
			pEnvTex->m_pTex->SetUpdateMask();
		}
		break;
	}

	// Just copy current BB to the render target and exit
	if (nPrFlags & FRT_RENDTYPE_COPYSCENE)
	{
		CRY_ASSERT(m_pRT->IsRenderThread());

		// Get current render target from the RT stack
		if (!CRenderer::CV_r_debugrefraction)
		{
			//FX_ScreenStretchRect(Tex); // should encode hdr format
		}
		else
			CClearSurfacePass::Execute(Tex, Clr_Debug);

		return true;
	}

	I3DEngine* eng = (I3DEngine*)gEnv->p3DEngine;
	Matrix44A  matProj, matView;

	float plane[4];
	bool  bUseClipPlane  = false;
	bool  bChangedCamera = false;

	static CCamera tmp_cam_mgpu = passInfo.GetCamera();
	CCamera tmp_cam             = passInfo.GetCamera();
	bool bMirror                = false;
	bool bOceanRefl             = false;

	passInfo.GetRenderView()->CalculateViewInfo();
	const auto& viewInfo = passInfo.GetRenderView()->GetViewInfo(CCamera::eEye_Left);

	// Set the camera
	if (nPrFlags & FRT_CAMERA_REFLECTED_WATERPLANE)
	{
		bOceanRefl = true;

		// Code Modification - Ocean Planar Reflection Camera: A fixed near plane prevents terrain and shoreline geometry from being progressively clipped as camera height changes.
		float fMinDist = 0.25f;
		// End of Code Modification - Ocean Planar Reflection Camera
		// Code Modification - Planar Reflection Independent Distance: The ocean far plane has its own control.
		float fMaxDist = PlanarReflections::GetReflectionFarPlane(CRenderer::CV_r_oceanplanarreflection_max_view_distance, eng->GetMaxViewDistance());
		// End of Code Modification - Planar Reflection Independent Distance

		Vec3 vPrevPos = tmp_cam.GetPosition();
		Vec4 pOceanParams0, pOceanParams1;
		eng->GetOceanAnimationParams(pOceanParams0, pOceanParams1);

		Plane Pl;
		Pl.n = Vec3(0, 0, 1);
		Pl.d = eng->GetWaterLevel();                                                      // + CRenderer::CV_r_waterreflections_offset;// - pOceanParams1.x;
		if ((vPrevPos | Pl.n) - Pl.d < 0)
		{
			Pl.d = -Pl.d;
			Pl.n = -Pl.n;
		}

		plane[0] = Pl.n[0];
		plane[1] = Pl.n[1];
		plane[2] = Pl.n[2];
		plane[3] = -Pl.d;

		Matrix44 camMat = viewInfo.viewMatrix;
		Vec3  vPrevDir  = Vec3(camMat(0, 2), camMat(1, 2), camMat(2, 2));
		Vec3  vPrevUp   = Vec3(camMat(0, 1), camMat(1, 1), camMat(2, 1));
		Vec3  vNewDir   = -Pl.MirrorVector(vPrevDir);
		Vec3  vNewUp    = -Pl.MirrorVector(vPrevUp);
		float fDot      = vPrevPos.Dot(Pl.n) - Pl.d;
		Vec3  vNewPos   = vPrevPos - Pl.n * 2.0f * fDot;
		Matrix34 m      = sMatrixLookAt(vNewDir, vNewUp, tmp_cam.GetAngles()[2]);

		// Code Modification - Ocean Planar Reflection Camera: Expose the legacy horizontal offset while keeping zero as the stable mathematically mirrored position.
		const float oceanCameraOffsetScale = clamp_tpl(CRenderer::CV_r_oceanplanarreflection_camera_offset, 0.0f, 2.0f);
		m.SetTranslation(vNewPos + Vec3(vNewDir.x, vNewDir.y, 0.0f) * oceanCameraOffsetScale);
		// End of Code Modification - Ocean Planar Reflection Camera

		tmp_cam.SetMatrix(m);

		// Code Modification - Ocean Planar Reflection Camera: Keep the near plane independent from the nearest water sector so reflected terrain remains stable while moving across the ocean.
		const float fDistOffset = fMinDist;
		// End of Code Modification - Ocean Planar Reflection Camera

		assert(pEnvTex);
		PREFAST_ASSUME(pEnvTex);
		tmp_cam.SetFrustum((int)(pEnvTex->m_pTex->GetWidth() * tmp_cam.GetProjRatio()), pEnvTex->m_pTex->GetHeight(), tmp_cam.GetFov(), fDistOffset, fMaxDist);

		// Allow camera update
		if (bMGPUAllowNextUpdate)
			tmp_cam_mgpu = tmp_cam;

		bChangedCamera = true;
		bUseClipPlane  = true;
		bMirror        = true;
		//gRenDev->m_renderThreadInfo[nThreadList].m_PersFlags |= RBPF_MIRRORCULL;
	}
	else if (nPrFlags & FRT_CAMERA_REFLECTED_PLANE)
	{

		float fMinDist = 0.25f;
		float fMaxDist = eng->GetMaxViewDistance();

		Vec3 vPrevPos = tmp_cam.GetPosition();

		if (pRes && pRes->m_pCamera)
		{
			tmp_cam = *pRes->m_pCamera;                                                                                                                             // Portal case
			//tmp_cam.SetPosition(Vec3(310, 150, 30));
			//tmp_cam.SetAngles(Vec3(-90,0,0));
			//tmp_cam.SetFrustum((int)(Tex->GetWidth()*tmp_cam.GetProjRatio()), Tex->GetHeight(), tmp_cam.GetFov(), fMinDist, tmp_cam.GetFarPlane());

			bUseClipPlane = false;
			bMirror       = false;
		}
		else
		{
			// Mirror case
			Plane Pl;
			pRE->mfGetPlane(Pl);
			//Pl.d = -Pl.d;
			if (pObj)
			{
				Matrix44 mat = pObj->GetMatrix().GetTransposed();
				Pl = TransformPlane(mat, Pl);
			}
			if ((vPrevPos | Pl.n) - Pl.d < 0)
			{
				Pl.d = -Pl.d;
				Pl.n = -Pl.n;
			}

			plane[0] = Pl.n[0];
			plane[1] = Pl.n[1];
			plane[2] = Pl.n[2];
			plane[3] = -Pl.d;

			//this is the new code to calculate the reflection matrix

			Matrix44 camMat = viewInfo.viewMatrix;

			Vec3  vPrevDir = Vec3(-camMat(0, 2), -camMat(1, 2), -camMat(2, 2));
			Vec3  vPrevUp  = Vec3(camMat(0, 1), camMat(1, 1), camMat(2, 1));
			Vec3  vNewDir  = Pl.MirrorVector(vPrevDir);
			Vec3  vNewUp   = Pl.MirrorVector(vPrevUp);
			float fDot     = vPrevPos.Dot(Pl.n) - Pl.d;
			Vec3  vNewPos  = vPrevPos - Pl.n * 2.0f * fDot;
			Matrix34A m    = sMatrixLookAt(vNewDir, vNewUp, tmp_cam.GetAngles()[2]);
			m.SetTranslation(vNewPos);
			tmp_cam.SetMatrix(m);

			//Matrix34 RefMatrix34 = CreateReflectionMat3(Pl);
			//Matrix34 matMir=RefMatrix34*tmp_cam.GetMatrix();
			//tmp_cam.SetMatrix(matMir);
			assert(Tex);
			tmp_cam.SetFrustum((int)(Tex->GetWidth() * tmp_cam.GetProjRatio()), Tex->GetHeight(), tmp_cam.GetFov(), fMinDist, fMaxDist);       //tmp_cam.GetFarPlane());
			bMirror       = true;
			bUseClipPlane = true;
		}

		bChangedCamera = true;
		//gRenDev->m_renderThreadInfo[nThreadList].m_PersFlags |= RBPF_MIRRORCULL;
	}
	else if (((nPrFlags & FRT_CAMERA_CURRENT) || (nPrFlags & FRT_RENDTYPE_CURSCENE)) && pRT->m_eOrder == eRO_PreDraw)
	{
		CRY_ASSERT(m_pRT->IsRenderThread());

		// Always restore stuff after explicitly changing...

		// get texture surface
		// Get current render target from the RT stack
		if (!CRenderer::CV_r_debugrefraction)
		{
			//FX_ScreenStretchRect(Tex);                                                                                                   // should encode hdr format
		}
		else
			CClearSurfacePass::Execute(Tex, Clr_Debug);

		return true;
	}
	/*	if (pRT->m_nFlags & FRT_CAMERA_CURRENT)
	   {
	   //m_RP.m_pIgnoreObject = pObj;

	   SetCamera(tmp_cam);
	   bChangedCamera = true;
	   bUseClipPlane = true;
	   }*/

	bool bRes = true;

	//gRenDev->m_renderThreadInfo[nThreadList].m_PersFlags |= RBPF_DRAWTOTEXTURE | RBPF_ENCODE_HDR;

	if (m_LogFile)
		Logv("*** Set RT for Water reflections ***\n");

	// TODO: ClearTexture()
	assert(pEnvTex);
	PREFAST_ASSUME(pEnvTex);

	CRenderOutputPtr pRenderOutput = nullptr;
	if (m_nGraphicsPipeline >= 3)
	{
		pRenderOutput = std::make_shared<CRenderOutput>(pEnvTex->m_pTex, pEnvTex->m_pTex->m_nWidth, pEnvTex->m_pTex->m_nHeight, pRT->m_bTempDepth, (pRT->m_nFlags & FRT_CLEAR), pRT->m_ClearColor, pRT->m_fClearDepth);
	}

	float fAnisoScale = 1.0f;
	{
		//gRenDev->m_renderThreadInfo[nThreadList].m_PersFlags |= RBPF_OBLIQUE_FRUSTUM_CLIPPING | RBPF_MIRRORCAMERA;     // | RBPF_MIRRORCULL; ??

		Plane obliqueClipPlane;
		obliqueClipPlane.n[0]      = plane[0];
		obliqueClipPlane.n[1]      = plane[1];
		obliqueClipPlane.n[2]      = plane[2];
		obliqueClipPlane.d         = plane[3];                                                                  // +0.25f;
		// Code Modification - Complete Planar Reflection Clip Plane: Preserve the physical world plane separately from its equation form and derive clipping from the reflected camera below.
		Plane worldReflectionPlane;
		worldReflectionPlane.n = Vec3(plane[0], plane[1], plane[2]);
		worldReflectionPlane.d = -plane[3];
		// End of Code Modification - Complete Planar Reflection Clip Plane
		fAnisoScale = plane[3];
		fAnisoScale = fabs(fabs(fAnisoScale) - passInfo.GetCamera().GetPosition().z);

		// Code Modification - Complete Planar Reflection Clip Plane: Apply the dedicated depth bias while keeping the physical ocean plane unchanged for camera mirroring.
		Plane worldClipPlane = worldReflectionPlane;
		const bool bDedicatedOceanClip = bOceanRefl && CRenderer::CV_r_oceanplanarreflection_clip_plane > 0;
		if (bDedicatedOceanClip)
		{
			worldClipPlane = PlanarReflections::BuildBelowSurfaceClipPlane(
				worldReflectionPlane,
				tmp_cam_mgpu,
				CRenderer::CV_r_oceanplanarreflection_clip_plane_depth).clipPlane;
		}
		if (!bOceanRefl || bDedicatedOceanClip)
		{
			ApplyPlanarReflectionClipPlane(tmp_cam, worldClipPlane);
			ApplyPlanarReflectionClipPlane(tmp_cam_mgpu, worldClipPlane);
		}
		else
		{
			tmp_cam.SetObliqueClipPlaneEnabled(false);
			tmp_cam_mgpu.SetObliqueClipPlaneEnabled(false);
		}
		// End of Code Modification - Complete Planar Reflection Clip Plane

		const bool bPlanarRefl = bOceanRefl || bMirror;
		// Code Modification - Ocean Planar Reflection Quality: The dedicated 5.5-compatible CVar owns ocean traversal independently from the legacy generic reflection quality.
		int nReflQuality = bOceanRefl
			? clamp_tpl(CRenderer::CV_r_oceanplanarreflection_quality, 0, 2)
			: (int)CV_r_reflections_quality;
		// End of Code Modification - Ocean Planar Reflection Quality
		// Code Modification - Complete Planar Reflection Scene: Ocean and material-plane reflections share complete scene traversal rather than the legacy quality mask that omitted most opaque geometry.
		int nRenderPassFlags = bPlanarRefl
			? OceanPlanarReflections::BuildRenderPassFlags(nReflQuality)
			: ((gRenDev->EF_GetRenderQuality()) ? SRenderingPassInfo::TERRAIN : 0);
		// End of Code Modification - Complete Planar Reflection Scene
		// Code Modification - Planar Reflection Shadows: Material mirrors reuse the ocean pass flags but have no
		// reflection-local lighting to read sun shadows, so they must not build the reflected shadow cascades.
		// The ocean capture also sets bMirror, so it is excluded explicitly.
		if (bMirror && !bOceanRefl)
			nRenderPassFlags &= ~SRenderingPassInfo::SHADOWS;
		// End of Code Modification - Planar Reflection Shadows

		// set reflection quality setting
		if (!bPlanarRefl)
		{
			switch (nReflQuality)
			{
			case 1:
				nRenderPassFlags |= SRenderingPassInfo::ENTITIES;
				break;
			case 2:
				nRenderPassFlags |= SRenderingPassInfo::TERRAIN_DETAIL_MATERIALS | SRenderingPassInfo::ENTITIES;
				break;
			case 3:
				nRenderPassFlags |= SRenderingPassInfo::STATIC_OBJECTS | SRenderingPassInfo::ENTITIES | SRenderingPassInfo::TERRAIN_DETAIL_MATERIALS;
				break;
			case 4:
			case 5:
				nRenderPassFlags |= SRenderingPassInfo::STATIC_OBJECTS | SRenderingPassInfo::ENTITIES | SRenderingPassInfo::TERRAIN_DETAIL_MATERIALS | SRenderingPassInfo::PARTICLES;
				break;
			}
		}

		if (bMirror)
		{
			pEnvTex->SetMatrix(tmp_cam);
		}

		SGraphicsPipelineDescription graphicsPipelineDesc;
		graphicsPipelineDesc.type = EGraphicsPipelineType::Minimum;
		// Code Modification - Ocean Planar Reflections: Keep ocean-only shader flags in the dedicated pass policy while preserving the generic render-to-texture pipeline behavior.
		graphicsPipelineDesc.shaderFlags = bPlanarRefl
			? OceanPlanarReflections::BuildShaderFlags(obliqueClipPlane.d < 0 || (bOceanRefl && CRenderer::IsOceanPlanarSkyOnly())) // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only, so no caustics.
			: (SHDF_ALLOWHDR | SHDF_NO_DRAWNEAR | SHDF_FORWARD_MINIMAL | SHDF_ALLOW_SKY);
		// End of Code Modification - Ocean Planar Reflections

		// disable caustics if camera above water
		if (!bPlanarRefl && obliqueClipPlane.d < 0)
			graphicsPipelineDesc.shaderFlags |= SHDF_NO_DRAWCAUSTICS;

		// Code Modification - Ocean Planar Reflections: Cache a separate pipeline because shader flags are immutable once a graphics pipeline key has been created.
		SGraphicsPipelineKey& nonOceanPipelineKey = bMirror ? m_materialPlanarReflectionPipelineKey : m_renderToTexturePipelineKey;
		SGraphicsPipelineKey& renderToTexturePipelineKey = bOceanRefl ? m_oceanPlanarReflectionPipelineKey : nonOceanPipelineKey;
		if (renderToTexturePipelineKey == SGraphicsPipelineKey::InvalidGraphicsPipelineKey)
		{
			renderToTexturePipelineKey = CreateGraphicsPipeline(graphicsPipelineDesc);
		}
		// End of Code Modification - Ocean Planar Reflections

		// Code Modification - Planar Reflection Independent Distance: Planar captures built here swap in the
		// ocean recursion ratio. Material mirrors are included because the 3D engine already resolves their
		// object and vegetation distances through the ocean controls, and the vegetation zoom correction
		// there must undo the same ratio the zoom was built with. Other render-to-texture views keep the
		// global ratio. Zero keeps the global ratio for every view.
		auto recursivePassInfo = [&]()
		{
			PlanarReflections::CScopedRecursionViewDistRatio viewDistRatio(bPlanarRefl ? CV_r_oceanplanarreflection_view_dist_ratio : 0.0f);
			return SRenderingPassInfo::CreateRecursivePassRenderingInfo(renderToTexturePipelineKey, bOceanRefl ? tmp_cam_mgpu : tmp_cam, nRenderPassFlags);
		}();
		// End of Code Modification - Planar Reflection Independent Distance

		// Code Modification - Ocean Planar Reflections: Build an explicit ocean view identity without treating the already mirrored ocean projection as a generic mirror camera.
		SRenderViewInfo::EFlags recursiveViewFlags = bOceanRefl
			? OceanPlanarReflections::BuildViewFlags()
			: SRenderViewInfo::eFlags_DrawToTexure;
		// End of Code Modification - Ocean Planar Reflections
		if (!(nPrFlags & FRT_CAMERA_REFLECTED_WATERPLANE)) // projection matrix is already mirrored for ocean reflections
			recursiveViewFlags |= SRenderViewInfo::eFlags_MirrorCamera;

		CRenderView* pRecursiveRenderView = recursivePassInfo.GetRenderView();
		pRecursiveRenderView->SetViewFlags(recursiveViewFlags);
		if (bOceanRefl)
		{
			pRecursiveRenderView->m_planarReflectionBlurScale = OceanPlanarReflections::GetBlurScale(pShader, pRes);
			pRecursiveRenderView->m_oceanPlanarBlurDistance = fAnisoScale;
			// Code Modification - Ocean Planar Reflection Clip Plane: The ocean set up the oblique
			// camera but never published the plane on its recursive view, so the per-fragment
			// rejection in the GBuffer and Z prepass had nothing to test against. The oblique
			// projection alone only skews the near plane, so geometry crossing the surface left a
			// remainder that kept writing depth, normals and albedo; voxel GI and occlusion then
			// read that remainder as visible. This is the same plane the oblique camera was built
			// from, in the dot(n, p) - w convention, and it stays zeroed while the dedicated ocean
			// clip CVar is off so the test cannot engage.
			pRecursiveRenderView->m_waterVolumePlanarPlane = bDedicatedOceanClip
				? Vec4(worldClipPlane.n.x, worldClipPlane.n.y, worldClipPlane.n.z, worldClipPlane.d)
				: Vec4(0.0f, 0.0f, 0.0f, 0.0f);
			// End of Code Modification - Ocean Planar Reflection Clip Plane
		}
		pRecursiveRenderView->AssignRenderOutput(pRenderOutput);
		pRecursiveRenderView->SetSkinningDataPools(GetSkinningDataPools());

		CCamera cam = recursivePassInfo.GetCamera();
		pRecursiveRenderView->SetCameras(&cam, 1);
		pRecursiveRenderView->SetPreviousFrameCameras(&cam, 1);

		ExecuteRenderThreadCommand(
			[=]
		{
			pRenderOutput->BeginRendering(pRecursiveRenderView);
			CGraphicsPipeline* pGraphicsPipeline = pRecursiveRenderView->GetGraphicsPipeline().get();
			pGraphicsPipeline->Resize(pRenderOutput->GetOutputResolution().x, pRenderOutput->GetOutputResolution().y);

		},
			ERenderCommandFlags::None
			);

		eng->RenderWorld(graphicsPipelineDesc.shaderFlags, recursivePassInfo, __FUNCTION__);

		ExecuteRenderThreadCommand(
			[=]
		{
			pRenderOutput->EndRendering(pRecursiveRenderView);
		},
			ERenderCommandFlags::None
			);
	}

	// Very Hi specs get anisotropic reflections
	int nReflQuality = (bOceanRefl) ? (int)CV_r_waterreflections_quality : (int)CV_r_reflections_quality;

	if (!bOceanRefl && nReflQuality >= 4 && bEnableAnisotropicBlur && Tex && Tex->GetDevTexture())
	{
		ExecuteRenderThreadCommand(
			[=]
		{
			CGraphicsPipeline* pGraphicsPipeline = FindGraphicsPipeline(passInfo.GetGraphicsPipelineKey()).get();
			pGraphicsPipeline->ExecuteAnisotropicVerticalBlur(Tex, 1, 8 * max(1.0f - min(fAnisoScale / 100.0f, 1.0f), 0.2f), 1, false);
		},
			ERenderCommandFlags::None
			);
	}

	if (m_LogFile)
		Logv("*** End RT for Water reflections ***\n");

	// todo: encode hdr format

	// increase frame id to support multiple recursive draws
	//gRenDev->m_renderThreadInfo[nThreadList].m_nFrameID++;

	return bRes;
}
