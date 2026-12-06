#include "core.h"
#include "examples.h"
#include "pattern.h"
#include <vulkan/vulkan.h>
#include <mpfr.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <stdexcept>

namespace {
void check(VkResult result, const char* call) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(call) + ": Vulkan error " + std::to_string(result));
}
#define VK_CHECK(call) check(call, #call)

double number(const std::string& s) {
    double value{};
    auto end = s.data() + s.size();
    auto r = std::from_chars(s.data(), end, value);
    if (r.ec != std::errc{} || r.ptr != end || !std::isfinite(value))
        throw std::runtime_error("Invalid GPU camera coordinate");
    return value;
}

struct Params {
    double re, im, step;
    uint32_t width, height, limit, refCount, firstTile, adaptive;
    double reLow, imLow, stepLow;
    uint32_t pathSize, side, holes, mirror, firstRow, rows;
    double yFactor;
    float patternScale;
};
static_assert(offsetof(Params, firstTile) == 40 && offsetof(Params, reLow) == 48
              && offsetof(Params, firstRow) == 88 && offsetof(Params, patternScale) == 104
              && sizeof(Params) <= 128
              && sizeof(Pixel) == 8 && sizeof(Point) == 16);

double residual(const std::string& s, double high, unsigned divisor = 1) {
    mpfr_t r;
    mpfr_init2(r, 192);
    mpfr_set_str(r, s.c_str(), 10, MPFR_RNDN);
    mpfr_div_ui(r, r, divisor, MPFR_RNDN);
    mpfr_sub_d(r, r, high, MPFR_RNDN);
    double low = mpfr_get_d(r, MPFR_RNDN);
    mpfr_clear(r);
    return low;
}

// The origin must survive at arbitrary scales. Anchor it to a retained
// cell (a,b) at relative position (a,b)/(n-1) inside the repeating tile.
// At each successive level this point falls into the same cell. Mirror at
// the axes when an anchor lies on the edge, unless all four corners survive.
// Coarse holes have their edges located in MPFR before projection to pixels.
std::vector<Point> carpetGrid(const View& v, Params& p) {
    auto error=patternError(v.pattern);
    if(!error.empty()) throw std::invalid_argument(error);
    const int n=v.pattern.side;
    p.side=n;p.holes=v.pattern.holes;
    auto removed=[&](int col,int row) {
        return (p.holes & (1u<<((n-1-row)*n+col)))!=0;
    };
    int ax=0,ay=0;
    bool corners=!removed(0,0)&&!removed(n-1,0)&&!removed(0,n-1)&&!removed(n-1,n-1);
    if(!removed(n/2,n/2))ax=ay=n/2;
    else if(!corners) {
        int best=n*n;
        for(int i=0;i<n;++i)for(int j=0;j<n;++j) {
            int dx=i-n/2,dy=j-n/2,d=dx*dx+dy*dy;
            if(!removed(i,j)&&d<best){ax=i;ay=j;best=d;}
        }
    }
    if(!corners)
        p.mirror=(ax==0?1u:ax==n-1?2u:0u)|(ay==0?4u:ay==n-1?8u:0u);
    struct Real {
        mpfr_t n;
        Real() { mpfr_init2(n,768); }
        ~Real() { mpfr_clear(n); }
        operator mpfr_ptr() { return n; }
    } x,y,step,period,pos,tmp,edge;
    constexpr auto rnd=MPFR_RNDN;
    mpfr_set_str(x,v.re.c_str(),10,rnd);
    mpfr_set_str(y,v.im.c_str(),10,rnd);
    mpfr_set_str(step,v.width.c_str(),10,rnd);
    mpfr_div_ui(step,step,p.width,rnd);
    double screen=std::max(double(p.width),p.height*p.yFactor);
    // The world coordinates may lie far outside FP64. Only quantities
    // relative to the current pixel size need to reach the GPU.
    mpfr_abs(tmp,mpfr_cmpabs(x,y)>0 ? x.n : y.n,rnd);
    mpfr_mul_d(pos,step,screen,rnd);
    mpfr_add(tmp,tmp,pos,rnd);
    long k=2+long(std::ceil(mpfr_get_exp(tmp.n)*std::log(2.)/std::log(double(n))));
    mpfr_set_ui(period,n,rnd);
    mpfr_pow_si(period,period,k,rnd);
    auto px=[&](Real& a) {
        mpfr_div(tmp,a,step,rnd);
        return mpfr_get_d(tmp,rnd);
    };
    auto modulo=[&](Real& a,int anchor) {
        mpfr_fmod(pos,a,period,rnd);
        if(mpfr_sgn(pos.n)<0) mpfr_add(pos,pos,period,rnd);
        if(anchor && anchor<n-1) {
            mpfr_mul_ui(tmp,period,anchor,rnd);
            mpfr_div_ui(tmp,tmp,n-1,rnd);
            mpfr_add(pos,pos,tmp,rnd);
            if(mpfr_cmp(pos,period)>=0)mpfr_sub(pos,pos,period,rnd);
        }
    };
    p.re=std::clamp(-px(x),-1e20,1e20);
    p.im=std::clamp(-px(y),-1e20,1e20);
    struct Cell {double lo,hi;int index;};
    // At most two cells along each axis intersect the enlarged viewport.
    // Use a single boundary evaluation for both neighbours to avoid seams.
    auto nearCells=[&](Real& a,int anchor,double origin,unsigned flip,Cell* cells) {
        modulo(a,anchor);
        mpfr_div(tmp,pos,period,rnd);
        int nearest=int(std::round(mpfr_get_d(tmp,rnd)*n));
        auto boundary=[&](int i){
            mpfr_mul_si(edge,period,i,rnd);
            mpfr_div_ui(edge,edge,n,rnd);
            mpfr_sub(edge,edge,pos,rnd);
            return std::clamp(px(edge),-1e20,1e20);
        };
        double left=boundary(nearest-1);
        int count=0;
        for(int i=nearest-1;i<=nearest;++i) {
            double right=boundary(i+1);
            if(left<screen && right>-screen) {
                int index=(i+n)%n;
                double middle=(std::max(left,-screen)+std::min(right,screen))*.5;
                if((flip==1 && middle<origin)||(flip==2 && middle>origin))index=n-1-index;
                cells[count++]={left,right,index};
            }
            left=right;
        }
        return count;
    };
    std::vector<Point> grid;
    p.adaptive=v.pattern==Pattern{}?4:5;
    p.limit=16;
    for(double periodPx=px(period); periodPx>n*.8*p.patternScale; periodPx=px(period)) {
        if(periodPx>2*n*screen) {
            Cell cols[2],rows[2];
            int nx=nearCells(x,ax,p.re,p.mirror&3,cols);
            int ny=nearCells(y,ay,p.im,p.mirror>>2,rows);
            for(int i=0;i<nx;++i)for(int j=0;j<ny;++j) {
                auto a=cols[i], b=rows[j];
                if(!removed(a.index,b.index))continue;
                double mx=(std::max(a.lo,-screen)+std::min(a.hi,screen))*.5;
                double my=(std::max(b.lo,-screen)+std::min(b.hi,screen))*.5;
                bool covered=false;
                // Dyadic-style nesting here uses base n, so the centre test
                // is sufficient to exclude smaller holes inside larger ones.
                for(unsigned q=0;q<p.pathSize;q+=2)
                    if(mx>=grid[q].re && my>=grid[q].im &&
                       mx<=grid[q+1].re && my<=grid[q+1].im)covered=true;
                if(covered)continue;
                grid.push_back({a.lo,b.lo});grid.push_back({a.hi,b.hi});
                p.pathSize+=2;
            }
        } else {
            if(grid.size()==p.pathSize) p.stepLow=periodPx;
            auto phase=[&](Real& a,int anchor) {
                modulo(a,anchor);
                mpfr_div(pos,pos,period,rnd);
                return mpfr_get_d(pos,rnd);
            };
            grid.push_back({phase(x,ax),phase(y,ay)});
        }
        mpfr_div_ui(period,period,n,rnd);
    }
    p.refCount=uint32_t(grid.size());
    return grid;
}

struct Buffer {
    VkBuffer handle{};
    VkDeviceMemory memory{};
    VkDeviceSize capacity{};
    void* mapped{};

    void release(VkDevice dev) {
        if (mapped) vkUnmapMemory(dev, memory);
        if (handle) vkDestroyBuffer(dev, handle, nullptr);
        if (memory) vkFreeMemory(dev, memory, nullptr);
        *this = {};
    }
};
}

struct Gpu::Impl {
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkPhysicalDeviceProperties props{};
    VkDevice dev{};
    VkQueue queue{};
    uint32_t family{}, timestampBits{};
    VkCommandPool commands{};
    VkCommandBuffer cmd{};
    VkFence fence{};
    VkQueryPool timer{};
    VkDescriptorPool descriptors{};
    VkDescriptorSetLayout setLayout{};
    VkDescriptorSet set{};
    VkPipelineLayout layout{};
    VkShaderModule shader{};
    VkPipeline pipeline{};
    Buffer pixels, orbit, readback;

    ~Impl() {
        if (dev) {
            vkDeviceWaitIdle(dev);
            vkDestroyCommandPool(dev, commands, nullptr);
            vkDestroyQueryPool(dev, timer, nullptr);
            vkDestroyFence(dev, fence, nullptr);
            vkDestroyPipeline(dev, pipeline, nullptr);
            vkDestroyShaderModule(dev, shader, nullptr);
            vkDestroyPipelineLayout(dev, layout, nullptr);
            vkDestroyDescriptorPool(dev, descriptors, nullptr);
            vkDestroyDescriptorSetLayout(dev, setLayout, nullptr);
            pixels.release(dev);
            orbit.release(dev);
            readback.release(dev);
            vkDestroyDevice(dev, nullptr);
        }
        if (instance) vkDestroyInstance(instance, nullptr);
    }

    void selectDevice() {
        VkInstanceCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        VK_CHECK(vkCreateInstance(&ici, nullptr, &instance));
        uint32_t count{};
        VK_CHECK(vkEnumeratePhysicalDevices(instance, &count, nullptr));
        std::vector<VkPhysicalDevice> devices(count);
        VK_CHECK(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
        int best = -1;
        for (auto d : devices) {
            VkPhysicalDeviceFeatures features;
            vkGetPhysicalDeviceFeatures(d, &features);
            VkPhysicalDeviceProperties info;
            vkGetPhysicalDeviceProperties(d, &info);
            if (!features.shaderFloat64 || info.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) continue;
            vkGetPhysicalDeviceQueueFamilyProperties(d, &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(d, &count, families.data());
            for (uint32_t i = 0; i < count; ++i) {
                auto flags = families[i].queueFlags;
                if (!(flags & VK_QUEUE_COMPUTE_BIT) || !families[i].timestampValidBits) continue;
                int score = (info.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 0)
                          + ((flags & VK_QUEUE_GRAPHICS_BIT) ? 0 : 1);
                if (score > best) {
                    best = score;
                    family = i;
                    timestampBits = families[i].timestampValidBits;
                    physical = d;
                    props = info;
                }
            }
        }
        if (!physical) throw std::runtime_error("No Vulkan GPU with FP64 and compute timestamps");
        float priority = 1.f;
        VkDeviceQueueCreateInfo qci{};
        qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qci.queueCount = 1;
        qci.queueFamilyIndex = family;
        qci.pQueuePriorities = &priority;
        VkPhysicalDeviceFeatures enabled{};
        enabled.shaderFloat64 = VK_TRUE;
        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.pEnabledFeatures = &enabled;
        VK_CHECK(vkCreateDevice(physical, &dci, nullptr, &dev));
        vkGetDeviceQueue(dev, family, 0, &queue);
    }

    void init(const std::vector<uint32_t>& code) {
        selectDevice();
        VkCommandPoolCreateInfo pci{};
        pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pci.queueFamilyIndex = family;
        VK_CHECK(vkCreateCommandPool(dev, &pci, nullptr, &commands));
        VkCommandBufferAllocateInfo cai{};
        cai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cai.commandPool = commands;
        cai.commandBufferCount = 1;
        VK_CHECK(vkAllocateCommandBuffers(dev, &cai, &cmd));
        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        VK_CHECK(vkCreateFence(dev, &fci, nullptr, &fence));
        VkQueryPoolCreateInfo tci{};
        tci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        tci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        tci.queryCount = 2;
        VK_CHECK(vkCreateQueryPool(dev, &tci, nullptr, &timer));

        VkDescriptorSetLayoutBinding bindings[2]{};
        for (uint32_t i = 0; i < 2; ++i)
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo sci{};
        sci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        sci.bindingCount = 2;
        sci.pBindings = bindings;
        VK_CHECK(vkCreateDescriptorSetLayout(dev, &sci, nullptr, &setLayout));
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
        VkDescriptorPoolCreateInfo dpci{};
        dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        dpci.maxSets = dpci.poolSizeCount = 1;
        dpci.pPoolSizes = &size;
        VK_CHECK(vkCreateDescriptorPool(dev, &dpci, nullptr, &descriptors));
        VkDescriptorSetAllocateInfo sai{};
        sai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        sai.descriptorPool = descriptors;
        sai.descriptorSetCount = 1;
        sai.pSetLayouts = &setLayout;
        VK_CHECK(vkAllocateDescriptorSets(dev, &sai, &set));

        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Params)};
        VkPipelineLayoutCreateInfo lci{};
        lci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        lci.setLayoutCount = lci.pushConstantRangeCount = 1;
        lci.pSetLayouts = &setLayout;
        lci.pPushConstantRanges = &push;
        VK_CHECK(vkCreatePipelineLayout(dev, &lci, nullptr, &layout));
        VkShaderModuleCreateInfo mci{};
        mci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        mci.codeSize = code.size()*sizeof(uint32_t);
        mci.pCode = code.data();
        VK_CHECK(vkCreateShaderModule(dev, &mci, nullptr, &shader));
        VkComputePipelineCreateInfo cpi{};
        cpi.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        cpi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        cpi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        cpi.stage.module = shader;
        cpi.stage.pName = "main";
        cpi.layout = layout;
        VK_CHECK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, nullptr, &pipeline));
    }

    void storage(Buffer& b, VkDeviceSize size, uint32_t binding) {
        if (size <= b.capacity) return;
        if (size > props.limits.maxStorageBufferRange)
            throw std::runtime_error("GPU storage buffer limit exceeded");
        b.release(dev);
        VkBufferCreateInfo ci{};
        ci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        ci.size = size;
        ci.usage = binding == 0 ? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT
                 : binding == 1 ? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT : VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VK_CHECK(vkCreateBuffer(dev, &ci, nullptr, &b.handle));
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(dev, b.handle, &req);
        VkPhysicalDeviceMemoryProperties mem{};
        vkGetPhysicalDeviceMemoryProperties(physical, &mem);
        uint32_t type = UINT32_MAX;
        auto need = binding == 0 ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
                                 : VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        auto prefer = binding == 2 ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        for (uint32_t i = 0; i < mem.memoryTypeCount; ++i) {
            auto flags = mem.memoryTypes[i].propertyFlags;
            if ((req.memoryTypeBits & (1u << i)) && (flags & need) == uint32_t(need)) {
                type = i;
                if (flags & prefer) break;
            }
        }
        if (type == UINT32_MAX) throw std::runtime_error("No coherent GPU memory available");
        VkMemoryAllocateInfo ai{};
        ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = type;
        VK_CHECK(vkAllocateMemory(dev, &ai, nullptr, &b.memory));
        VK_CHECK(vkBindBufferMemory(dev, b.handle, b.memory, 0));
        if (binding != 0) VK_CHECK(vkMapMemory(dev, b.memory, 0, size, 0, &b.mapped));
        b.capacity = size;
        if (binding == 2) return; // Host staging buffer, never bound to the shader.
        VkDescriptorBufferInfo info{b.handle, 0, size};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = set;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo = &info;
        vkUpdateDescriptorSets(dev, 1, &write, 0, nullptr);
    }

    double dispatch(const Params& p, uint32_t groups, bool last) {
        VK_CHECK(vkResetCommandPool(dev, commands, 0));
        VkCommandBufferBeginInfo bi{};
        bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(cmd, &bi));
        vkCmdResetQueryPool(cmd, timer, 0, 2);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(p), &p);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timer, 0);
        vkCmdDispatch(cmd, groups, 1, 1);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timer, 1);
        if (last) {
            VkMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
            barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0, 1, &barrier, 0, nullptr, 0, nullptr);
            VkBufferCopy copy{0, 0, VkDeviceSize(p.width)*p.rows*sizeof(Pixel)};
            vkCmdCopyBuffer(cmd, pixels.handle, readback.handle, 1, &copy);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                                 0, 1, &barrier, 0, nullptr, 0, nullptr);
        }
        VK_CHECK(vkEndCommandBuffer(cmd));
        VK_CHECK(vkResetFences(dev, 1, &fence));
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        VK_CHECK(vkQueueSubmit(queue, 1, &submit, fence));
        VK_CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        uint64_t ticks[2]{};
        VK_CHECK(vkGetQueryPoolResults(dev, timer, 0, 2, sizeof(ticks), ticks, sizeof(uint64_t),
                                       VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
        uint64_t diff = (ticks[1] - ticks[0]) & (UINT64_MAX >> (64 - timestampBits));
        return double(diff) * props.limits.timestampPeriod * 1e-6;
    }
};

Gpu::Gpu(const std::vector<uint32_t>& code) : impl(std::make_unique<Impl>()) {
    impl->init(code);
}
Gpu::~Gpu() = default;
std::string Gpu::name() const { return impl->props.deviceName; }
View carpetHome() { return {"0","0","5",512,true}; }

Frame Gpu::render(const View& v, int w, int h, const std::vector<Point>& reference,
                  const std::function<bool()>& cancel) {
    return renderBand(v,w,h,0,h,reference,cancel);
}

Frame Gpu::renderBand(const View& v, int w, int h, int firstRow, int rows,
                      const std::vector<Point>& reference, const std::function<bool()>& cancel,
                      double yFactor, float patternScale) {
    if (w <= 0 || h <= 0 || firstRow < 0 || rows <= 0 || rows > h-firstRow ||
        !std::isfinite(yFactor) || yFactor <= 0 || !std::isfinite(patternScale) || patternScale < 1 ||
        v.limit <= 0 || reference.size() == 1)
        throw std::runtime_error("Invalid render parameters");
    if (cancel && cancel()) return {};
    Params p{v.carpet?0.:number(v.re), v.carpet?0.:number(v.im), v.carpet?1.:number(v.width)/w,
             uint32_t(w), uint32_t(h), uint32_t(v.limit), uint32_t(reference.size()), 0};
    p.firstRow=uint32_t(firstRow);
    p.rows=uint32_t(rows);
    p.yFactor=yFactor;
    p.patternScale=patternScale;
    if (p.step <= 0) throw std::runtime_error("Invalid pixel width");
    // Forced direct FP64 at deep magnification is a benchmark control.
    std::vector<Point> grid;
    if (v.carpet) grid=carpetGrid(v,p);
    else if(int id=simpleGpuFormula(v.formula)) {
        p.adaptive=10+id;
        p.reLow=v.formula.a;p.imLow=v.formula.b;
    }
    else if (reference.empty() && number(v.width) >= 1e-7) {
        p.adaptive = 1;
        p.reLow = residual(v.re, p.re);
        p.imLow = residual(v.im, p.im);
        p.stepLow = residual(v.width, p.step, p.width);
    }
    size_t count = size_t(w)*size_t(rows);
    if (count > impl->props.limits.maxStorageBufferRange/sizeof(Pixel))
        throw std::runtime_error("Image too large for GPU buffer");
    impl->storage(impl->pixels, count*sizeof(Pixel), 0);
    impl->storage(impl->readback, count*sizeof(Pixel), 2);
    const auto& input=v.carpet?grid:reference;
    impl->storage(impl->orbit, std::max(size_t(1),input.size())*sizeof(Point), 1);
    if (!input.empty())
        std::memcpy(impl->orbit.mapped, input.data(), input.size()*sizeof(Point));

    // Bound worst-case work per submission and allow cancellation between submissions.
    uint32_t tiles = ((p.width+7)/8) * ((p.rows+7)/8);
    auto budget = reference.empty() ? 512000000u : 128000000u;
    double ms = 0;
    auto run = [&](uint32_t total, uint32_t work) {
        auto batch = std::clamp(work/64/p.limit, 1u, impl->props.limits.maxComputeWorkGroupCount[0]);
        p.firstTile = 0;
        while (p.firstTile < total) {
            if (cancel && cancel()) return false;
            auto groups = std::min(total - p.firstTile, batch);
            ms += impl->dispatch(p, groups, p.firstTile+groups == total);
            p.firstTile += groups;
        }
        return !cancel || !cancel();
    };
    if (!run(tiles, budget)) return {};
    auto data = static_cast<const Pixel*>(impl->readback.mapped);
    int refined=0;
    if (!v.carpet && (p.adaptive == 1 || !reference.empty())) {
        // Compact the sparse retries so expensive DD arithmetic is done in
        // full workgroups. Coordinates in this list are local to the band.
        std::vector<Point> retry;
        for (uint32_t i = 0; i < count; ++i)
            if (data[i].iter == UINT32_MAX-1)
                retry.push_back({double(i%p.width), double(i/p.width)});
        if (!retry.empty()) {
            refined=int(retry.size());
            p.adaptive = reference.empty()?2:3;
            p.refCount = uint32_t(retry.size());
            if (!reference.empty()) {
                p.stepLow = residual(v.width,p.step,p.width);
                p.pathSize = uint32_t(reference.size());
                auto low=orbitResiduals(v);
                retry.insert(retry.end(),reference.begin(),reference.end());
                retry.insert(retry.end(),low.begin(),low.end());
            }
            impl->storage(impl->orbit, retry.size()*sizeof(Point), 1);
            std::memcpy(impl->orbit.mapped, retry.data(), retry.size()*sizeof(Point));
            if (!run((p.refCount+63)/64, 48000000u)) return {};
        }
    }
    return {std::vector<Pixel>(data, data+count), ms, refined};
}
