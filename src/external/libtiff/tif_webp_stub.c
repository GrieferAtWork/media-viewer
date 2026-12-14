/*
 * tif_webp_stub.c - encoder entry points for the WebP compression unit.
 *
 * libtiff's tif_webp.c implements both decoding and encoding of WebP
 * compressed TIFF data. libwebp.lib in this project is decode-only (see
 * src\external\libwebp\build.bat), so the encoder entry points tif_webp.c
 * calls are defined here as stubs that report a failure. Reading WebP TIFFs
 * works; writing one is rejected with an error message.
 */

#include "webp/encode.h"

int WebPConfigInitInternal(WebPConfig *config, WebPPreset preset,
                           float quality, int abi_version)
{
    (void)config;
    (void)preset;
    (void)quality;
    (void)abi_version;
    return 0;
}

int WebPValidateConfig(const WebPConfig *config)
{
    (void)config;
    return 0;
}

int WebPPictureInitInternal(WebPPicture *picture, int abi_version)
{
    (void)abi_version;
    if (picture != NULL)
    {
        picture->error_code = VP8_ENC_ERROR_INVALID_CONFIGURATION;
    }
    return 0;
}

void WebPPictureFree(WebPPicture *picture)
{
    (void)picture;
}

int WebPPictureImportRGB(WebPPicture *picture, const uint8_t *rgb, int stride)
{
    (void)picture;
    (void)rgb;
    (void)stride;
    return 0;
}

int WebPPictureImportRGBA(WebPPicture *picture, const uint8_t *rgba,
                          int stride)
{
    (void)picture;
    (void)rgba;
    (void)stride;
    return 0;
}

int WebPEncode(const WebPConfig *config, WebPPicture *picture)
{
    (void)config;
    if (picture != NULL)
    {
        picture->error_code = VP8_ENC_ERROR_INVALID_CONFIGURATION;
    }
    return 0;
}
