#pragma once

#include <cstddef>

#if defined(_MSC_VER)
#include <ppl.h>
#elif defined(__APPLE__)
#include <dispatch/dispatch.h>
#include <exception>
#include <vector>
#endif

namespace lv::detail::cloth {

#if defined(_MSC_VER) || defined(__APPLE__)
inline constexpr bool ParallelJobs=true;
#else
inline constexpr bool ParallelJobs=false;
#endif

// Each batch joins before the next solver phase. Only independent output
// ranges may be written by a job. Browser builds use the calling thread.
template<class Work>
void RunJobs(std::size_t count,const Work& work) {
    if (count==0) { return; }
    if (count==1) { work(0); return; }
#if defined(_MSC_VER)
    concurrency::parallel_for(std::size_t{0},count,work);
#elif defined(__APPLE__)
    struct Batch {
        const Work& Run;
        std::vector<std::exception_ptr> Errors;
    } batch{work,std::vector<std::exception_ptr>(count)};
    dispatch_apply_f(count,DISPATCH_APPLY_AUTO,&batch,[](void* context,std::size_t index) {
        auto& jobs=*static_cast<Batch*>(context);
        try { jobs.Run(index); }
        catch (...) { jobs.Errors[index]=std::current_exception(); }
    });
    for (const auto& error:batch.Errors) { if (error) { std::rethrow_exception(error); } }
#else
    for (std::size_t i=0;i<count;++i) { work(i); }
#endif
}

} // namespace lv::detail::cloth
