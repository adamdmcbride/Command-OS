// Link only this test translation unit, without an OpenCL library.
#define SPVTRY_TEST
#include "spvtry.cpp"
#include <cassert>
#include <cstring>

enum class Case { Good, Multiple, Absent, Context, Create, Build, Status, Release };
static Case mode;
static int contexts, programs, built;
cl_int clGetPlatformIDs(cl_uint, cl_platform_id *p, cl_uint *num) {
    *num = mode == Case::Multiple ? 2 : 1;
    *p = reinterpret_cast<cl_platform_id>(1);
    return CL_SUCCESS;
}
cl_int clGetDeviceIDs(cl_platform_id, cl_device_type t, cl_uint, cl_device_id *p, cl_uint *num) {
    assert(t == CL_DEVICE_TYPE_GPU);
    if (mode == Case::Absent) return CL_DEVICE_NOT_FOUND;
    *p = reinterpret_cast<cl_device_id>(1);
    *num = 1;
    return CL_SUCCESS;
}
cl_int clGetDeviceInfo(cl_device_id, cl_device_info k, size_t n, void *out, size_t *) {
    assert(k == CL_DEVICE_IL_VERSION && n >= 11);
    std::strcpy(static_cast<char *>(out), "SPIR-V_1.0");
    return CL_SUCCESS;
}
cl_context clCreateContext(const cl_context_properties *, cl_uint, const cl_device_id *,
                           void (*)(const char *,const void *,size_t,void *),void *,cl_int *e) {
    if (mode == Case::Context) { *e = CL_OUT_OF_HOST_MEMORY; return nullptr; }
    *e = CL_SUCCESS;
    ++contexts;
    return reinterpret_cast<cl_context>(1);
}
cl_program clCreateProgramWithIL(cl_context, const void *, size_t, cl_int *e) {
    if (mode == Case::Create) { *e = CL_INVALID_VALUE; return nullptr; }
    *e = CL_SUCCESS;
    ++programs;
    return reinterpret_cast<cl_program>(1);
}
cl_int clBuildProgram(cl_program, cl_uint, const cl_device_id *, const char *,void (*)(cl_program,void *),void *) {
    return ++built == 2 && mode == Case::Build ? CL_BUILD_PROGRAM_FAILURE : CL_SUCCESS;
}
cl_int clGetProgramBuildInfo(cl_program,cl_device_id,cl_program_build_info k,size_t,void *out,size_t *n) {
    if (k == CL_PROGRAM_BUILD_STATUS)
        *static_cast<cl_build_status *>(out) = mode == Case::Status ? CL_BUILD_ERROR : CL_BUILD_SUCCESS;
    else { *n = 0; assert(k == CL_PROGRAM_BUILD_LOG); }
    return CL_SUCCESS;
}
cl_int clReleaseProgram(cl_program) { --programs; return mode==Case::Release ? CL_INVALID_PROGRAM : CL_SUCCESS; }
cl_int clReleaseContext(cl_context) { --contexts; return CL_SUCCESS; }
int main(int argc, char **argv) {
    assert(argc == 4 && build_all(1,argv) == 2);
    for (auto c : {Case::Good, Case::Multiple, Case::Absent, Case::Context, Case::Create,
                   Case::Build, Case::Status, Case::Release}) {
        built = 0;
        mode = c;
        const int expected = c == Case::Good ? 0 : c <= Case::Context ? 2 : 1;
        assert(build_all(argc,argv) == expected && contexts == 0 && programs == 0);
        if (c == Case::Build || c == Case::Good) assert(built == 3);
    }
    mode = Case::Good;
    argv[2] = const_cast<char *>("/dev/null");
    assert(build_all(argc,argv) == 1 && contexts == 0 && programs == 0);
    std::puts("SPVTRY_TEST_PASS");
}
