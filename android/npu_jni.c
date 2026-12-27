#include <jni.h>
#include "npu.h"

JNIEXPORT jboolean JNICALL Java_com_vigil_engine_NpuActivity_measure(JNIEnv *env, jobject obj, jstring path) {
    (void)obj;
    const char *s = (*env)->GetStringUTFChars(env,path,NULL);
    if (!s) return JNI_FALSE;
    FILE *out = fopen(s,"a");
    (*env)->ReleaseStringUTFChars(env,path,s);
    if (!out) return JNI_FALSE;
    npu_test(out);
    return fclose(out)==0;
}
