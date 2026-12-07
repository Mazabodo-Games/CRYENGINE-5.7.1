echo 'usage: PakShaders.bat ^<shader platform^> ^<engine root directory^>'
echo 'available platforms:'
echo '    D3D11 (DX11 *and* DX12!)'
echo '    Vulkan'
echo '    Orbis (PS4)'
echo '    Durango (Xbox One)'
echo on

set zip=7za.exe
set cp=xcopy /S /V /I /F /Y

set rootdir=%2

set user=%rootdir%\USER
set user1=%rootdir%\USER1
set user2=%rootdir%\USER2
set shadersdir=Shaders\Cache\%1
set shadercachedir=Shadercache\%1
set usershadersdir=%user%\%shadersdir%

%rootdir%\Tools\%zip% a -tzip -mx0 -r %rootdir%\Engine\ShaderCache.pak %user%\shaders\

set outdir=%user1%\%shadersdir%
mkdir %outdir%

%cp% %usershadersdir%\Common.cfib %outdir%
%cp% %usershadersdir%\FXConstantDefs.cfib %outdir%
%cp% %usershadersdir%\FXSamplerDefs.cfib %outdir%
%cp% %usershadersdir%\FXSetupEnvVars.cfib %outdir%
%cp% %usershadersdir%\FXStreamDefs.cfib %outdir%
%cp% %usershadersdir%\fallback.cfxb %outdir%
%cp% %usershadersdir%\FixedPipelineEmu.cfxb %outdir%
%cp% %usershadersdir%\Scaleform.cfxb %outdir%
%cp% %usershadersdir%\Stereo.cfxb %outdir%
%cp% %usershadersdir%\lookupdata.bin %outdir%

set outdir=%user1%\%shadercachedir%
mkdir %outdir%

%cp% %usershadersdir%\CGPShaders\Scaleform@* %outdir%\CGPShaders\
%cp% %usershadersdir%\CGVShaders\Scaleform@* %outdir%\CGVShaders\
%cp% %usershadersdir%\CGPShaders\Scaleform\* %outdir%\CGPShaders\
%cp% %usershadersdir%\CGVShaders\Scaleform\* %outdir%\CGVShaders\
%cp% %usershadersdir%\CGPShaders\FixedPipelineEmu@* %outdir%\CGPShaders\
%cp% %usershadersdir%\CGVShaders\FixedPipelineEmu@* %outdir%\CGVShaders\
%cp% %usershadersdir%\CGPShaders\FixedPipelineEmu\* %outdir%\CGPShaders\
%cp% %usershadersdir%\CGVShaders\FixedPipelineEmu\* %outdir%\CGVShaders\
%cp% %usershadersdir%\CGPShaders\Stereo@* %outdir%\CGPShaders\
%cp% %usershadersdir%\CGVShaders\Stereo@* %outdir%\CGVShaders\
%cp% %usershadersdir%\CGPShaders\Stereo\* %outdir%\CGPShaders\
%cp% %usershadersdir%\CGVShaders\Stereo\* %outdir%\CGVShaders\
%cp% %usershadersdir%\lookupdata.bin* %outdir%

set outdir=%user2%\%shadersdir%
mkdir %outdir%

%cp% %usershadersdir%\*.cfib %outdir%\
%cp% %usershadersdir%\*.cfxb %outdir%\

%rootdir%\Tools\%zip% a -tzip -mx0 -r %rootdir%\Engine\ShaderCacheStartup.pak %user1%\shaders\
%rootdir%\Tools\%zip% a -tzip -mx0 -r %rootdir%\Engine\ShaderCacheStartup.pak %user1%\shaders\

%rootdir%\Tools\%zip% a -tzip -mx0  -r %rootdir%\Engine\ShadersBin.pak %user2%\shaders\
%rootdir%\Tools\%zip% a -tzip -mx0  -r %rootdir%\Engine\ShadersBin.pak %user2%\shaders\
