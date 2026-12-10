# Third-party notices / Mentions des composants tiers

🇬🇧 HaLow WebCfg's own code is under the MIT licence (see `LICENSE`). The components below
keep their own terms.
🇫🇷 Le code propre à HaLow WebCfg est sous licence MIT (voir `LICENSE`). Les composants
ci-dessous gardent leurs propres conditions.

---

## lwIP (webcfg/lwip/)

lwIP 2.1, in the variant shipped with Taixin's hgSDK (taken from
[RNode_Halow_Firmware](https://github.com/I-AM-ENGINEER/RNode_Halow_Firmware)).
Local changes are listed in `webcfg/lwip/README.webcfg`. This code is compiled into the firmware.
/ Variante livrée avec le hgSDK de Taixin ; changements listés dans `webcfg/lwip/README.webcfg`.
Ce code est compilé dans le firmware.

```
Copyright (c) 2001-2004 Swedish Institute of Computer Science.
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.
3. The name of the author may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED
WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
OF SUCH DAMAGE.
```

## Taixin hgSDK v1.6.4.3-38054 "wnb" (not included / non inclus)

🇬🇧 The radio stack (`libtxw4002a.a`), the RTOS and the board support code come from
Taixin's hgSDK. They are **not stored in this repository**: the build downloads them,
at a pinned commit and with SHA-256 checks, from LilyGO's public repository
[Xinyuan-LilyGO/T-Halow-P4](https://github.com/Xinyuan-LilyGO/T-Halow-P4).
`patches/sdk-webcfg.patch` modifies three SDK files at build time and contains a few
context lines from them. A firmware image built from this project contains Taixin's code;
Taixin's terms apply to that part. No licence for the SDK is published with it.

🇫🇷 La pile radio (`libtxw4002a.a`), le système temps réel et le code de la carte viennent
du hgSDK de Taixin. Ils **ne sont pas stockés dans ce dépôt** : la compilation les
télécharge, à un commit figé et avec vérification SHA-256, depuis le dépôt public de LilyGO.
`patches/sdk-webcfg.patch` modifie trois fichiers du SDK à la compilation et en contient
quelques lignes de contexte. Une image de firmware construite avec ce projet contient du
code Taixin, soumis aux conditions de Taixin. Aucune licence n'est publiée avec ce SDK.

## Build tools / Outils de compilation (not included / non inclus)

- C-SKY GCC toolchain, downloaded by the CI from
  [I-AM-ENGINEER/csky-toolchain](https://github.com/I-AM-ENGINEER/csky-toolchain) (GPL, with the GCC runtime exception).
- Flashing tool / outil de flashage :
  [RNode_Halow_OTA_Flasher](https://github.com/I-AM-ENGINEER/RNode_Halow_OTA_Flasher).
