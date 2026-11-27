# Reflexo planar de WaterVolume na CRYENGINE 5.7.1

Ao ligar o planar no Woodland, o render target mostrava sobretudo o céu e o Sandbox travava depois de alguns segundos. Duas correções no renderer resolveram os sintomas reproduzidos.

- **Geometria da margem.** Em `D3DFXPipeline.cpp`, a câmera refletida passou a usar a altura assinada do plano da água no cálculo do recorte, como na 5.5.2 modificada. A conversão para a equação do plano ocorre dentro de `ApplyClipPlane`. Isso recuperou árvores e rochas no RT e na superfície.
- **Travamento.** Em `WaterVolumePlanarReflectionSelection.cpp`, `SelectDominantPlane` rodava na thread principal e usava `PROFILE_LABEL_SCOPE`, que emitia timestamps na GPU. A validação D3D11 registrou `CORRUPTED_MULTITHREADING` em `ID3D11DeviceContext::End`. A troca por `FUNCTION_PROFILER_RENDERER()` mede o trabalho na CPU e evita disputar o contexto imediato com a thread de render.
- **Nuvens.** Em `VolumetricClouds.cpp`, os nomes das texturas de trabalho e do histórico passaram a incluir o identificador do pipeline. A vista principal e a refletida podem usar resoluções diferentes. Manter os dois conjuntos pode aumentar o uso de VRAM.

## Verificação no Woodland

Compile `CryRenderD3D11` em Profile. No GameSDK, abra `levels/singleplayer/woodland/woodland.level`, posicione a câmera diante da margem e execute cada linha separadamente. Deixe o planar ligado entre os passos 3 e 4.

```text
r_WaterVolumePlanarReflection 0
r_ShowRenderTarget -l WaterVolumePlanarReflection
r_WaterVolumePlanarReflection 1
r_WaterVolumePlanarReflection 0
```

Em 28/11/2026, o Sandbox manteve o planar ativo por 90 segundos. As capturas do renderer mostraram geometria e nuvens no RT planar e a volta ao SSR após desligar. A equivalência dos controles de normais da shader de água com a 5.5.2 ficou para uma etapa posterior.
