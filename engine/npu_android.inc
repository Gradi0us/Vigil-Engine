#include <android/hardware_buffer.h>
#include <android/NeuralNetworks.h>
#include <dlfcn.h>
#include <stdbool.h>

// Thứ tự toán tử và kiểu dùng ở đây theo bảng Neuron Adapter API Reference.
// Giữ trọng số đến hết biên dịch vì Neuron có thể mượn vùng hằng lớn.
typedef struct {
    int32_t type;
    uint32_t rank;
    const uint32_t *dims;
    float scale;
    int32_t zero;
} Operand;

typedef struct {
    void *lib, *model, *comp, *mem[2], *device;
    AHardwareBuffer *buf[2];
    size_t size[2];
    int neuron, count;
    double compile_ms;
    int (*Model_create)(void **);
    int (*Model_addOperand)(void *, const Operand *);
    int (*Model_setOperandValue)(void *, int32_t, const void *, size_t);
    int (*Model_addOperation)(void *, int32_t, uint32_t, const uint32_t *, uint32_t, const uint32_t *);
    int (*Model_identifyInputsAndOutputs)(void *, uint32_t, const uint32_t *, uint32_t, const uint32_t *);
    int (*Model_finish)(void *);
    int (*Model_getSupportedOperationsForDevices)(const void *, const void *const *, uint32_t, bool *);
    int (*Model_getSupportedOperations)(void *, bool *, uint32_t);
    int (*Compilation_create)(void *, void **);
    int (*Compilation_createForDevices)(void *, const void *const *, uint32_t, void **);
    int (*Compilation_finish)(void *);
    int (*Memory_createFromAHardwareBuffer)(const AHardwareBuffer *, void **);
    int (*Execution_create)(void *, void **);
    int (*Execution_setInputFromMemory)(void *, int32_t, const Operand *, const void *, size_t, size_t);
    int (*Execution_setOutputFromMemory)(void *, int32_t, const Operand *, const void *, size_t, size_t);
    int (*neuron_input)(void *, uint32_t, const Operand *, const void *, size_t, size_t);
    int (*neuron_output)(void *, uint32_t, const Operand *, const void *, size_t, size_t);
    int (*Execution_compute)(void *);
    int (*Execution_startComputeWithDependencies)(void *, const void *const *, uint32_t, uint64_t, void **);
    int (*Event_createFromSyncFenceFd)(int, void **);
    int (*Event_getSyncFenceFd)(const void *, int *);
    int (*Event_wait)(void *);
    void (*Event_free)(void *);
    void (*Model_free)(void *);
    void (*Compilation_free)(void *);
    void (*Memory_free)(void *);
    void (*Execution_free)(void *);
    int (*getDeviceCount)(uint32_t *);
    int (*getDevice)(uint32_t, void **);
    int (*Device_getType)(const void *, int32_t *);
    int (*Device_getName)(const void *, const char **);
} Driver;

static const char *const libs[] = {
    "libneuralnetworks.so", "libneuronusdk_adapter.mtk.so",
    "libneuronusdk_adapter.10.mtk.so", "libneuronusdk_adapter.9.mtk.so"
};

static int load_api(Driver *d, NpuBackend *b) {
    d->neuron = b->kind != 0;
    d->lib = dlopen(libs[b->kind], RTLD_NOW | RTLD_LOCAL);
    if (!d->lib) {
        snprintf(b->reason, sizeof b->reason, "%.190s", dlerror());
        return NPU_UNAVAILABLE;
    }
    char symbol[128];
#define LOAD(x) do { snprintf(symbol,sizeof symbol,"%s%s",d->neuron?"Neuron":(#x[0]=='g'?"ANeuralNetworks_":"ANeuralNetworks"),#x); \
    d->x = dlsym(d->lib,symbol); } while (0)
#define NEED(x) do { LOAD(x); if (!d->x) { snprintf(b->reason,sizeof b->reason,"thiếu %s",symbol); return NPU_UNAVAILABLE; } } while (0)
    NEED(Model_create); NEED(Model_free); NEED(Model_addOperand); NEED(Model_addOperation);
    NEED(Model_setOperandValue); NEED(Model_identifyInputsAndOutputs); NEED(Model_finish);
    NEED(Compilation_finish); NEED(Compilation_free);
    NEED(Memory_createFromAHardwareBuffer); NEED(Memory_free);
    NEED(Execution_create); NEED(Execution_free); NEED(Execution_compute);
    if (!d->neuron) {
        NEED(Execution_setInputFromMemory); NEED(Execution_setOutputFromMemory);
    } else {
        d->neuron_input = dlsym(d->lib,"NeuronExecution_setInputFromMemory");
        d->neuron_output = dlsym(d->lib,"NeuronExecution_setOutputFromMemory");
        if (!d->neuron_input || !d->neuron_output) {
            strcpy(b->reason,"thiếu NeuronExecution_setInput/OutputFromMemory");
            return NPU_UNAVAILABLE;
        }
    }
    if (d->neuron) {
        NEED(Model_getSupportedOperations); NEED(Compilation_create);
    } else {
        NEED(getDeviceCount); NEED(getDevice); NEED(Device_getName); NEED(Device_getType);
        NEED(Model_getSupportedOperationsForDevices); NEED(Compilation_createForDevices);
    }
    LOAD(Execution_startComputeWithDependencies);
    LOAD(Event_createFromSyncFenceFd); LOAD(Event_getSyncFenceFd); LOAD(Event_wait); LOAD(Event_free);
    b->sync_fd = d->Execution_startComputeWithDependencies && d->Event_createFromSyncFenceFd &&
                 d->Event_getSyncFenceFd && d->Event_wait && d->Event_free;
#undef NEED
#undef LOAD
    return 0;
}

static bool accelerator(Driver *d, int i) {
    int32_t type;
    return i >= 0 && !d->getDevice(i, &d->device) && !d->Device_getType(d->device, &type)
        && type == ANEURALNETWORKS_DEVICE_ACCELERATOR;
}

static uint32_t elements(const NpuGraph *g,int output);
static int np_graph(Npu **n,NpuBackend *b,int mode,int half,float gain,NpuGraph *p) {
    *p=(NpuGraph){.width=ROI_TILE,.height=ROI_TILE,.filter=mode,.fp16=half,.gain=gain};
    for(int i=0;i<2;i++) {
        AHardwareBuffer_Desc desc={.width=elements(p,i)*(1+half),.height=1,.layers=1,
            .format=AHARDWAREBUFFER_FORMAT_BLOB,.usage=AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER |
            AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN};
        if(AHardwareBuffer_allocate(&desc,i?&p->output:&p->input)) {
            if(i) AHardwareBuffer_release(p->input);
            return NPU_UNAVAILABLE;
        }
    }
    int rc=npu_build(n,b,p);
    // npu_build giữ cả hai AHB đến khi giải phóng driver.
    AHardwareBuffer_release(p->input);
    AHardwareBuffer_release(p->output);
    return rc;
}

static bool np_supported(NpuBackend *b) {
    if(b->reason[0]) return false;
    for(int half=0;half<=1;half++) for(int m=NPU_RCAS;m<=NPU_OPTICS_LIGHT;m++) {
        Npu *n=NULL;
        NpuGraph g;
        if(!np_graph(&n,b,m,half,.85f,&g)) { npu_free(n); return true; }
    }
    strcpy(b->reason,"không dựng được đồ thị lọc");
    return false;
}

int npu_probe(NpuBackend *list, int cap) {
    if (!list || cap <= 0) return 0;
    int used = 0,failed=0;
    NpuBackend rejected[32];
    for (int k = 1; k <= 4 && used < cap; k++) {
        Driver d = {0};
        NpuBackend b = {.kind=k%4};
        snprintf(b.name,sizeof b.name,"%s",libs[b.kind]);
        if (load_api(&d,&b) || b.kind) {
            if(np_supported(&b)) list[used++]=b;
            else if(failed<32) rejected[failed++]=b;
        }
        else {
            uint32_t count = 0;
            int start = used;
            if (d.getDeviceCount(&count)) snprintf(b.reason,sizeof b.reason,"getDeviceCount lỗi");
            else for (uint32_t i=0; i<count && used<cap; i++) {
                if (!accelerator(&d,i)) continue;
                const char *name = NULL;
                d.Device_getName(d.device,&name);
                snprintf(b.name,sizeof b.name,"NNAPI[%u] %.100s",i,name ? name : "?");
                b.device = i;
                NpuBackend test=b;
                if(np_supported(&test)) list[used++]=test;
                else if(failed<32) rejected[failed++]=test;
            }
            if (used == start) {
                if (!b.reason[0]) strcpy(b.reason,"không có ACCELERATOR");
                if(failed<32) rejected[failed++]=b;
            }
        }
        if (d.lib) dlclose(d.lib);
    }
    for(int i=0;i<failed && used<cap;i++) list[used++]=rejected[i];
    return used;
}

static void destroy_driver(void *arg) {
    Driver *d = arg;
    if (d->comp) d->Compilation_free(d->comp);
    if (d->model) d->Model_free(d->model);
    for (int i=0; i<2; i++) {
        if (d->mem[i]) d->Memory_free(d->mem[i]);
        if (d->buf[i]) AHardwareBuffer_release(d->buf[i]);
    }
    if (d->lib) dlclose(d->lib);
    free(d);
}

static int execute_driver(Npu *n) {
    Driver *d = n->driver;
    void *e = NULL, *dep = NULL, *event = NULL;
    int rc = NPU_DRIVER;
    if (d->Execution_create(d->comp,&e)) goto done;
    if (d->neuron) {
        if (d->neuron_input(e,0,NULL,d->mem[0],0,d->size[0]) ||
            d->neuron_output(e,0,NULL,d->mem[1],0,d->size[1])) goto done;
    } else if (
        d->Execution_setInputFromMemory(e,0,NULL,d->mem[0],0,d->size[0]) ||
        d->Execution_setOutputFromMemory(e,0,NULL,d->mem[1],0,d->size[1])) goto done;
    if (n->sync && (n->input < 0 || !d->Event_createFromSyncFenceFd(n->input,&dep))) {
        const void *deps[] = {dep};
        if (!d->Execution_startComputeWithDependencies(e,dep ? deps : NULL,dep ? 1 : 0,0,&event)) {
            int fd = -1;
            if (!d->Event_getSyncFenceFd(event,&fd) && fd >= 0) publish(n,fd);
            // Chỉ luồng phụ thu hồi sự kiện. Bên gọi chờ eventfd có hạn.
            rc = d->Event_wait(event) ? NPU_DRIVER : 0;
            goto done;
        }
        // Lần nộp lỗi có thể đã làm execution không dùng lại được.
        rc = NPU_FD;
        goto done;
    }
    if (n->sync && n->input >= 0 && (rc = await_fd(n->input,n->deadline))) goto done;
    rc = d->Execution_compute(e) ? NPU_DRIVER : 0;
done:
    if (event) d->Event_free(event);
    if (dep) d->Event_free(dep);
    if (e) d->Execution_free(e);
    return rc;
}

static int operand(Driver *d, uint32_t *id, int type, uint32_t rank, const uint32_t *shape,
                   float scale, const void *data, size_t bytes) {
    Operand op = {type,rank,shape,scale,0};
    *id = d->count++;
    return d->Model_addOperand(d->model,&op) ||
           (data && d->Model_setOperandValue(d->model,*id,data,bytes));
}

static int compile_checked(Driver *d,uint32_t count) {
    bool supported[96]={0};
    const void *devices[]={d->device};
    if(!count || count>96) return NPU_INVALID;
    int rc=d->neuron ? d->Model_getSupportedOperations(d->model,supported,count)
                     : d->Model_getSupportedOperationsForDevices(d->model,devices,1,supported);
    if(rc) return NPU_UNAVAILABLE;
    for(unsigned i=0;i<count;i++) if(!supported[i]) return NPU_UNAVAILABLE;
    double start=now_ms();
    rc=d->neuron ? d->Compilation_create(d->model,&d->comp)
                 : d->Compilation_createForDevices(d->model,devices,1,&d->comp);
    if(!rc) rc=d->Compilation_finish(d->comp);
    d->compile_ms=now_ms()-start;
    return rc ? NPU_DRIVER : 0;
}

#include "npu_filters.inc"

static uint32_t elements(const NpuGraph *g,int output) {
    if(!g->filter) return g->width*g->height*(output && g->upscale ? 4 : 1);
    if(!output) return 3*(g->width+2)*(g->height+2);
    return g->width*g->height*(g->filter==NPU_OPTICS_LIGHT ? 12 : 3);
}

static int compile_graph(Driver *d, const NpuGraph *g) {
    uint32_t shape[] = {1,g->height,g->width,1}, input, x, scalar[3];
    int type = g->fp16 ? ANEURALNETWORKS_TENSOR_FLOAT16 : ANEURALNETWORKS_TENSOR_QUANT8_ASYMM_SIGNED;
    float scale = g->fp16 ? 0 : 1.f/128;
    if (d->Model_create(&d->model) || operand(d,&input,type,4,shape,scale,NULL,0)) return NPU_DRIVER;
    x = input;
    for (int32_t i=0; i<=2; i++)
        if (operand(d,&scalar[i],ANEURALNETWORKS_INT32,0,NULL,0,&i,4)) return NPU_DRIVER;
    union { __fp16 half[36]; int8_t quant[36]; } weights[2] = {0};
    int32_t bias[4] = {0};
    for (int layer=0; layer<=g->upscale; layer++) {
        uint32_t channels = layer ? 4 : 1, filter[] = {channels,3,3,1}, w, b;
        shape[3] = channels;
        // Pha chẵn lấy tâm, pha lẻ lấy trung bình với phải/dưới. Biên ngoài bằng 0.
        for (unsigned c=0; c<channels; c++) {
            int nx = 1+(c&1), ny = 1+(c>>1);
            for (int y=0; y<ny; y++) for (int i=0; i<nx; i++) {
                int j = c*9+4+y*3+i;
                if (g->fp16) weights[layer].half[j] = 1.f/(nx*ny);
                else weights[layer].quant[j] = 64/(nx*ny);
            }
        }
        if (operand(d,&w,type,4,filter,g->fp16?0:1.f/64,&weights[layer],channels*9*(1+g->fp16)) ||
            operand(d,&b,g->fp16?type:ANEURALNETWORKS_TENSOR_INT32,1,&channels,scale/64,bias,channels*(g->fp16?2:4)))
            return NPU_DRIVER;
        uint32_t args[] = {x,w,b,scalar[1],scalar[1],scalar[1],scalar[0]};
        if (operand(d,&x,type,4,shape,scale,NULL,0) ||
            d->Model_addOperation(d->model,ANEURALNETWORKS_CONV_2D,7,args,1,&x)) return NPU_DRIVER;
    }
    if (g->upscale) {
        uint32_t args[] = {x,scalar[2]};
        shape[1] *= 2; shape[2] *= 2; shape[3] = 1;
        if (operand(d,&x,type,4,shape,scale,NULL,0) ||
            d->Model_addOperation(d->model,ANEURALNETWORKS_DEPTH_TO_SPACE,2,args,1,&x)) return NPU_DRIVER;
    }
    if (d->Model_identifyInputsAndOutputs(d->model,1,&input,1,&x) || d->Model_finish(d->model))
        return NPU_DRIVER;
    return compile_checked(d,g->upscale ? 3 : 1);
}

int npu_build(Npu **out, const NpuBackend *backend, const NpuGraph *g) {
    if (!out) return NPU_INVALID;
    *out = NULL;
    if (!backend || (unsigned)backend->kind > 3 || !g || !g->width || !g->height ||
        g->width>16384 || g->height>16384 || (unsigned)g->fp16>1 || (unsigned)g->upscale>1 ||
        (unsigned)g->filter>NPU_OPTICS_LIGHT ||
        (g->filter && (g->upscale || g->width>4096 || g->height>4096 ||
            (g->width|g->height)&1 || !(g->gain>=0 && g->gain<=1.4f))) ||
        !g->input || !g->output || g->input==g->output) return NPU_INVALID;
    NpuBackend b = *backend;
    Npu *n = allocate_job();
    Driver *d = calloc(1,sizeof *d);
    if (!n || !d) { free(d); npu_free(n); return NPU_SYSTEM; }
    n->driver = d; n->execute = execute_driver; n->destroy = destroy_driver;
    int rc = load_api(d,&b);
    if (!rc && !b.kind && !accelerator(d,b.device)) rc = NPU_UNAVAILABLE;
    n->sync = b.sync_fd && backend->sync_fd;
    for (int i=0; !rc && i<2; i++) {
        AHardwareBuffer *a = i ? g->output : g->input;
        AHardwareBuffer_Desc desc;
        AHardwareBuffer_describe(a,&desc);
        d->size[i] = elements(g,i)*(1+g->fp16);
        if (desc.format != AHARDWAREBUFFER_FORMAT_BLOB || desc.width < d->size[i]) rc = NPU_INVALID;
        else {
            AHardwareBuffer_acquire(a);
            d->buf[i] = a;
            if (d->Memory_createFromAHardwareBuffer(a,&d->mem[i])) rc = NPU_DRIVER;
        }
    }
    if (!rc) rc = g->filter ? compile_filter(d,g) : compile_graph(d,g);
    if (rc) npu_free(n);
    else *out = n;
    return rc;
}
