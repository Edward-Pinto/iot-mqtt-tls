#pragma once

// Única fuente de verdad de la versión del firmware.
// - Local/release manual: actualiza este valor al sacar un release.
// - CI: scripts/add_env_defines.py inyecta FIRMWARE_VERSION desde el entorno
//   (el workflow lo define con el tag vX.Y.Z o como dev-YYYY-MM-DD_HH-MM).
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "v1.4.2"
#endif
