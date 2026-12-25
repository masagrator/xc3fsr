#include "drawhook.hpp"
#include "fg.hpp"
#include "census.hpp"
#include "debug.hpp"
#include <cstring>

// Reference 5.1
namespace drawhook {
    namespace {
        PFNNVNCOMMANDBUFFERDRAWARRAYSPROC realArrays;
        PFNNVNCOMMANDBUFFERDRAWELEMENTSPROC realElements;
        PFNNVNCOMMANDBUFFERDRAWELEMENTSBASEVERTEXPROC realElementsBv;
        PFNNVNCOMMANDBUFFERDRAWARRAYSINSTANCEDPROC realArraysInst;
        PFNNVNCOMMANDBUFFERDRAWELEMENTSINSTANCEDPROC realElementsInst;
        PFNNVNCOMMANDBUFFERDRAWARRAYSINDIRECTPROC realArraysInd;
        PFNNVNCOMMANDBUFFERDRAWELEMENTSINDIRECTPROC realElementsInd;
#define XC2_SITE reinterpret_cast<uintptr_t>(__builtin_return_address(0))
        // Reference 5.2
#define XC2_BEFORE(kind, n, inst, direct) XDBG(if (!census::BeforeDraw(c, XC2_SITE, census::kind, n, inst, direct)) return;)
#define XC2_AFTER(kind, n, inst) XDBG(census::AfterDraw(c, XC2_SITE, census::kind, n, inst);)
        void DrawArrays(NVNcommandBuffer* c, NVNdrawPrimitive p, int first, int n) {
            XC2_BEFORE(D_ARRAYS, n, 1, true) fg::BeforeDraw(c, XC2_SITE); realArrays(c, p, first, n); XC2_AFTER(D_ARRAYS, n, 1)
        }
        void DrawElements(NVNcommandBuffer* c, NVNdrawPrimitive p, NVNindexType t, int n, NVNbufferAddress a) {
            XC2_BEFORE(D_ELEMENTS, n, 1, true) fg::BeforeDraw(c, XC2_SITE); realElements(c, p, t, n, a); XC2_AFTER(D_ELEMENTS, n, 1)
        }
        void DrawElementsBv(NVNcommandBuffer* c, NVNdrawPrimitive p, NVNindexType t, int n, NVNbufferAddress a, int bv) {
            XC2_BEFORE(D_ELEMENTS_BV, n, 1, true) fg::BeforeDraw(c, XC2_SITE); realElementsBv(c, p, t, n, a, bv); XC2_AFTER(D_ELEMENTS_BV, n, 1)
        }
        void DrawArraysInst(NVNcommandBuffer* c, NVNdrawPrimitive p, int first, int n, int bi, int inst) {
            XC2_BEFORE(D_ARRAYS_INST, n, inst, true) fg::BeforeDraw(c, XC2_SITE); realArraysInst(c, p, first, n, bi, inst); XC2_AFTER(D_ARRAYS_INST, n, inst)
        }
        void DrawElementsInst(NVNcommandBuffer* c, NVNdrawPrimitive p, NVNindexType t, int n, NVNbufferAddress a, int bv, int bi, int inst) {
            XC2_BEFORE(D_ELEMENTS_INST, n, inst, true) fg::BeforeDraw(c, XC2_SITE); realElementsInst(c, p, t, n, a, bv, bi, inst); XC2_AFTER(D_ELEMENTS_INST, n, inst)
        }
        void DrawArraysInd(NVNcommandBuffer* c, NVNdrawPrimitive p, NVNbufferAddress a) {
            XC2_BEFORE(D_ARRAYS_IND, 0, 0, false) fg::BeforeDraw(c, XC2_SITE); realArraysInd(c, p, a); XC2_AFTER(D_ARRAYS_IND, 0, 0)
        }
        void DrawElementsInd(NVNcommandBuffer* c, NVNdrawPrimitive p, NVNindexType t, NVNbufferAddress ia, NVNbufferAddress a) {
            XC2_BEFORE(D_ELEMENTS_IND, 0, 0, false) fg::BeforeDraw(c, XC2_SITE); realElementsInd(c, p, t, ia, a); XC2_AFTER(D_ELEMENTS_IND, 0, 0)
        }
#undef XC2_BEFORE
#undef XC2_AFTER
#undef XC2_SITE
    }

    PFNNVNGENERICFUNCPTRPROC Wrap(const char* name, PFNNVNGENERICFUNCPTRPROC real) {
#define XC2_WRAP(str, var, type, fn) if (!strcmp(name, str)) { var = reinterpret_cast<type>(real); return reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(fn); }
        XC2_WRAP("nvnCommandBufferDrawArrays", realArrays, PFNNVNCOMMANDBUFFERDRAWARRAYSPROC, DrawArrays)
        XC2_WRAP("nvnCommandBufferDrawElements", realElements, PFNNVNCOMMANDBUFFERDRAWELEMENTSPROC, DrawElements)
        XC2_WRAP("nvnCommandBufferDrawElementsBaseVertex", realElementsBv, PFNNVNCOMMANDBUFFERDRAWELEMENTSBASEVERTEXPROC, DrawElementsBv)
        XC2_WRAP("nvnCommandBufferDrawArraysInstanced", realArraysInst, PFNNVNCOMMANDBUFFERDRAWARRAYSINSTANCEDPROC, DrawArraysInst)
        XC2_WRAP("nvnCommandBufferDrawElementsInstanced", realElementsInst, PFNNVNCOMMANDBUFFERDRAWELEMENTSINSTANCEDPROC, DrawElementsInst)
        XC2_WRAP("nvnCommandBufferDrawArraysIndirect", realArraysInd, PFNNVNCOMMANDBUFFERDRAWARRAYSINDIRECTPROC, DrawArraysInd)
        XC2_WRAP("nvnCommandBufferDrawElementsIndirect", realElementsInd, PFNNVNCOMMANDBUFFERDRAWELEMENTSINDIRECTPROC, DrawElementsInd)
#undef XC2_WRAP
        XDBG(return census::Wrap(name, real);)   // Reference 5.3
        return real;
    }
}
