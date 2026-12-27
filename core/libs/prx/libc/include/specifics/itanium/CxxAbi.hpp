#ifndef CORE_LIBS_PRX_LIBC_INCLUDE_ITANIUM_CXXABI_HPP
#define CORE_LIBS_PRX_LIBC_INCLUDE_ITANIUM_CXXABI_HPP

#include <cxxabi.h>

#ifdef __APPLE__
#include <cstddef>
#include <typeinfo>

// libc++abi exports these classes but declares them in no public header. The layouts are those of the Itanium ABI,
// which the guest's type information follows as well.
namespace __cxxabiv1 {

class __class_type_info : public std::type_info {
public:
    ~__class_type_info() override;
    enum __sub_kind { __unknown = 0 };
    struct __upcast_result;
    struct __dyncast_result;
};

class __si_class_type_info : public __class_type_info {
public:
    ~__si_class_type_info() override;
    const __class_type_info* __base_type;
};

struct __base_class_type_info {
    const __class_type_info* __base_type;
    long __offset_flags;
};

class __vmi_class_type_info : public __class_type_info {
public:
    ~__vmi_class_type_info() override;
    unsigned int __flags;
    unsigned int __base_count;
    __base_class_type_info __base_info[1];
};

class __pbase_type_info : public std::type_info {
public:
    ~__pbase_type_info() override;
    unsigned int __flags;
    const std::type_info* __pointee;
};

class __pointer_type_info : public __pbase_type_info {
public:
    ~__pointer_type_info() override;
};

class __pointer_to_member_type_info : public __pbase_type_info {
public:
    ~__pointer_to_member_type_info() override;
    const __class_type_info* __context;
};

}
#endif

#endif
