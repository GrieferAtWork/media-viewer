/* ---------------------------------------------------------------------------
   shader-embed - turn src/app/gpu_shader.hlsl into src/app/gpu_shader_code.h:
   the vertex and pixel shader compiled to DXBC (vs_5_0 / ps_5_0), written as C
   byte arrays so the app needs no shader compiler at runtime.

   Usage: tools\shader-embed\shader-embed.exe <input.hlsl> <output.h>
   --------------------------------------------------------------------------- */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <d3dcompiler.h>

static const char* header =
    "/* gpu_shader_code.h - the media pane shader compiled to DXBC (vs_5_0 and\n"
    "   ps_5_0). Generated artifact: regenerate with tools/shader-embed whenever\n"
    "   src/app/gpu_shader.hlsl changes. */\n"
    "#ifndef APP_GPU_SHADER_CODE_H\n"
    "#define APP_GPU_SHADER_CODE_H\n"
    "#include <stddef.h>\n\n";

static char* read_file(const char* path, size_t* out_size)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* data = (char*)malloc((size_t)size + 1);
    if (!data || fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return NULL;
    }
    data[size] = '\0';
    fclose(f);
    *out_size = (size_t)size;
    return data;
}

static int write_blob(FILE* out, const char* name, const ID3DBlob* blob)
{
    const unsigned char* bytes = (const unsigned char*)blob->lpVtbl->GetBufferPointer(blob);
    size_t size = blob->lpVtbl->GetBufferSize(blob);

    fprintf(out, "static const unsigned char %s[] = {\n", name);
    for (size_t i = 0; i < size; i += 18) {
        fprintf(out, "    ");
        for (size_t j = i; j < i + 18 && j < size; ++j)
            fprintf(out, "0x%02x%s", bytes[j], (j + 1 < size) ? ", " : ",");
        fprintf(out, "\n");
    }
    fprintf(out, "};\n");
    fprintf(out, "static const size_t %s_size = %zu;\n\n", name, size);
    return 0;
}

static ID3DBlob* compile(const char* source, size_t size, const char* file,
                         const char* entry, const char* target)
{
    ID3DBlob* code = NULL;
    ID3DBlob* errors = NULL;
    HRESULT hr = D3DCompile(source, size, file, NULL, NULL, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        fprintf(stderr, "[error] %s: %s\n", entry,
                errors ? (const char*)errors->lpVtbl->GetBufferPointer(errors) : "compile failed");
        return NULL;
    }
    if (errors) errors->lpVtbl->Release(errors);
    return code;
}

int main(int argc, char** argv)
{
    const char* in  = argc > 1 ? argv[1] : "src/app/gpu_shader.hlsl";
    const char* out = argc > 2 ? argv[2] : "src/app/gpu_shader_code.h";

    size_t size = 0;
    char* source = read_file(in, &size);
    if (!source) {
        fprintf(stderr, "[error] cannot read %s\n", in);
        return 1;
    }

    ID3DBlob* vs = compile(source, size, in, "VS", "vs_5_0");
    ID3DBlob* ps = compile(source, size, in, "PS", "ps_5_0");
    if (!vs || !ps) {
        free(source);
        return 1;
    }

    FILE* f = fopen(out, "wb");
    if (!f) {
        fprintf(stderr, "[error] cannot write %s\n", out);
        return 1;
    }
    fputs(header, f);
    write_blob(f, "g_shader_vs", vs);
    write_blob(f, "g_shader_ps", ps);
    fputs("#endif\n", f);
    fclose(f);

    printf("[ok] %s: vs %zu bytes, ps %zu bytes\n", out,
           vs->lpVtbl->GetBufferSize(vs), ps->lpVtbl->GetBufferSize(ps));

    vs->lpVtbl->Release(vs);
    ps->lpVtbl->Release(ps);
    free(source);
    return 0;
}
