<!-- Code Modification - Texture Toolkit Documentation: short user guide of the scripting commands and the alias folder. -->
# Texture Toolkit

Janela: menu **Tools > Texture Toolkit**, com as abas **Converter**, **Link** e **DDS to TIF**.

## Comandos Python (`texturetoolkit`)

Não abrem diálogos e funcionam sem a janela. Os que devolvem texto devolvem JSON.

| Comando | O que faz |
|---|---|
| `open()` | Abre a janela. |
| `capture_window(path, tab=-1)` | Salva a janela aberta em PNG (sem capturar a tela). `tab`: 0 Converter, 1 Link, 2 DDS to TIF. |
| `get_options()` | Valores efetivos de todas as opções. |
| `scan_folder(folder)` | Lista conjuntos, saídas e avisos. Não grava nada. |
| `convert_folder(src, dst='', dry_run=True, remove_sources=False)` | Converte. `dst` vazio grava ao lado de cada fonte. **Só grava com `dry_run=False`.** |
| `set_option(name, value)` | Muda uma opção (tabela abaixo). `name` e `value` são texto. |
| `restore_last()` | Devolve os arquivos movidos, apagados ou sobrescritos pela última conversão. |
| `find_textures(material, folder='')` | Propõe uma textura por slot. `material` vazio = material atual do Material Editor. |
| `link_material(material, folder='', dry_run=True, min_confidence=-1)` | Propõe e, com `dry_run=False`, aplica e salva. `min_confidence` negativo usa a opção. |
| `dds_to_tif(dds, out_folder='', split_channels=False)` | Exporta um DDS (também de dentro de pacote) como TIF. `out_folder` vazio grava ao lado do DDS. |
| `status()` | Estado do trabalho atual e último erro. |
| `cancel()` | Cancela no próximo ponto seguro. |
| `report(path)` | Grava em CSV a última análise ou conversão. |

```python
import json
print(json.loads(texturetoolkit.scan_folder('D:/projeto/Assets/textures/rocha')))
texturetoolkit.set_option('flip_green', 'auto')
texturetoolkit.convert_folder('D:/projeto/Assets/textures/rocha', dry_run=False)
texturetoolkit.report('D:/relatorio.csv')
```

## Fontes depois da conversão

- Padrão: as fontes dos conjuntos convertidos com sucesso vão para a subpasta `_SourceTextures`, com cópia verificada fora do projeto.
- `set_option('source_policy', 'keep')` deixa as fontes onde estão.
- Apagar só acontece com `remove_sources=True` na chamada (na janela, na caixa "Delete sources instead of moving them").
- A confirmação na janela segue o CVar `ed_ConfirmTextureConversion` (1 = perguntar, 0 = não perguntar). Os comandos Python nunca perguntam.

## Opções de `set_option`

Valem para os comandos Python até fechar o editor; a janela usa os próprios controles. Booleanos: `1/0`, `true/false`, `on/off`.

| Nome | Valores | Padrão |
|---|---|---|
| `naming` | `library` (`_Albedo`, `_Spec`), `engine` (`_diff`, `_spec`) | `library` |
| `recursive` | booleano | 1 |
| `metal_rough` | booleano | 1 |
| `linear_physical` | booleano | 0 |
| `dielectric_specular` | 0 a 255 (sRGB) | 40 |
| `dielectric_f0` | 0 a 1 (linear; convertido para sRGB) | |
| `multiply_ao` | booleano | 1 |
| `opacity_in_albedo` | booleano | 1 |
| `flip_green` | `off`, `on`, `auto` (pelo nome) | `off` |
| `roughness_srgb` | booleano | 0 |
| `resize_mismatched` | booleano | 1 |
| `default_gloss` | 0 a 255 | 128 |
| `normal_without_gloss_ddn` | booleano | 0 |
| `normal_from_height` | booleano (gera `_ddna` da altura quando falta normal e bump) | 1 |
| `normal_from_height_strength` | 0 a 100 | 4 |
| `existing` | `skip`, `overwrite`, `rename` | `skip` |
| `source_policy` | `move`, `keep` | `move` |
| `rc_test` | booleano | 1 |
| `accept_non_standard` | booleano | 1 |
| `adjust_material` | booleano | 1 |
| `height_feature` | booleano | 0 |
| `min_confidence` | 0 a 1 | 0.7 |
| `dds_overwrite` | booleano | 0 |

## Pasta de nomes (aliases)

`<engine>/Editor/TextureToolkit/NameAliases/*.xml`

Cada XML tem a raiz `<NameAliases>` e é relido a cada análise, sem recompilar:

- `<Type name="Albedo"><Alias name="base_color"/></Type>` associa um sufixo a um tipo de mapa.
- `<Packed r="AmbientOcclusion" g="Roughness" b="Metallic" a=""><Alias name="orm"/></Packed>` descreve imagens com vários mapas nos canais.
- `<Markers>` lista palavras retiradas do nome (`<Ignored>`) e as que indicam o sentido do verde do normal (`<OpenGlNormal>`, `<DirectXNormal>`).

Maiúsculas e os separadores `_ - . espaço` são ignorados. Cada nome só pode existir uma vez na pasta inteira; o nome mais longo no fim do arquivo vence.
<!-- End of Code Modification - Texture Toolkit Documentation -->
