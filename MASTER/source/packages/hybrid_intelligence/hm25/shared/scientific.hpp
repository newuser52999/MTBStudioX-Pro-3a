#pragma once
// Optional offline adapter for modules in a CPython host. The host owns the
// interpreter and must hold its GIL. Never include in a real-time target.
#include <Python.h>
namespace mtb::hm25 {
// Returns a new Unicode reference, or nullptr with the Python exception intact.
// Pass the original decimal strings, not a round-tripped binary64 approximation.
inline PyObject* scientific(PyObject* request_json,Py_ssize_t budget) {
    if(!PyUnicode_Check(request_json)){
        PyErr_SetString(PyExc_TypeError,"expected JSON string");
        return nullptr;
    }
    PyObject* engine=PyImport_ImportModule("shared.hm25");
    if(!engine) return nullptr;
    PyObject* result=PyObject_CallMethod(engine,"answer","On",request_json,budget);
    Py_DECREF(engine);
    return result;
}
}
