#include "shared/scientific.hpp"
static PyObject* calculate(PyObject*,PyObject* args){
    PyObject* request=nullptr;
    Py_ssize_t budget=0;
    if(!PyArg_ParseTuple(args,"Un",&request,&budget)) return nullptr;
    return mtb::hm25::scientific(request,budget);
}
static PyMethodDef methods[]={{"calculate",calculate,METH_VARARGS,"Offline decimal request."},{nullptr,nullptr,0,nullptr}};
static PyModuleDef module={PyModuleDef_HEAD_INIT,"hm25_test",nullptr,-1,methods};
PyMODINIT_FUNC PyInit_hm25_test(){return PyModule_Create(&module);}
