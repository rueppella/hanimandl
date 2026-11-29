#include "trust.hpp"

// Oeffentlicher Stamm, den das Geraet fuer HTTPS prueft. Kein privater Schluessel.
const char kRootPem[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIEMzCCApugAwIBAgIBADANBgkqhkiG9w0BAQsFADANMQswCQYDVQQGEwJERTAe\n"
    "Fw0yNjExMjgxOTEyMTZaFw00MTExMjQxOTEyMTZaMA0xCzAJBgNVBAYTAkRFMIIB\n"
    "ojANBgkqhkiG9w0BAQEFAAOCAY8AMIIBigKCAYEApre5nV5Ov++Gd60so3w69Aad\n"
    "Qc8d5YgQSAECdT6sdk4EAK3Djwb4BplI09B3wNQDRb+G60FB0OlxMooELn2UR6RA\n"
    "bj2KJqMRTQ7oEFw/yW4gsWUdH7bMMCGIRU+CgC62UQa0kvLovAi9xna5M+0lvoEr\n"
    "B2Ohx/IXkJqgl4TEOvqN2rnVMcbnGkW0iz9gT3ZIcPQOLy0uGM+GjU2wP9mWv01e\n"
    "/hk1FyZRNEWNX4bGOPi/lkgqHS1EQF8HrWiix5OA1XIsDwG/vFNmD5/p8O4QB+Mj\n"
    "OYqnSBc11UHTMaA4O1ud7dvhb+3ZYPsAlngXG7vvUPuzT9UoItAdA/cAKj5XDowR\n"
    "g6t4XChoox/4UQ/cak/pTORu3kvnGXTjiKuRkZTScAEAoRPUaeGbz6CPd9Kku3Bk\n"
    "RdpPOWsgoyKdv7TYoxVNXsF5//IUlNWRMjHcjyPqei6GaYYt+GbEpL9GElASJgxD\n"
    "jkjtMto4q4i3LQdYfVbqkvNfQ5o2xBVpnLxtFtaJAgMBAAGjgZ0wgZowNwYJYIZI\n"
    "AYb4QgENBCoWKE9QTnNlbnNlIEdlbmVyYXRlZCBDZXJ0aWZpY2F0ZSBBdXRob3Jp\n"
    "dHkwHQYDVR0OBBYEFPJ2XpyYlDgFKiuhoYtlunOOaQaAMB8GA1UdIwQYMBaAFPJ2\n"
    "XpyYlDgFKiuhoYtlunOOaQaAMA8GA1UdEwEB/wQFMAMBAf8wDgYDVR0PAQH/BAQD\n"
    "AgGGMA0GCSqGSIb3DQEBCwUAA4IBgQCVQmZlKZS+E0z4zN8AC6SwXFtxoq/5lvFc\n"
    "qCzLgEDELbzXuDaTUr+jdX8vz/t5iOh/NNpuVBy+nLyUYljAp0CQxu0++VOgpu/Q\n"
    "l0FpH+5lU1ft6bS+w5sPTPTFuWKOqP7x1yUhwgD+U7T1M20QiOm0ru+6YmHK0goH\n"
    "+9fwfAHvTKhrbAbeAecljxfT+Zd2zZTFD22V+Yv1Z25iPq7athw4rwkW3B/rJmeQ\n"
    "1xRndbHdgRw3E5GUw6QIBqdtfLAI9aLrP9PFzuekhqNWcgMfsATSLNgtnQ3g9T7b\n"
    "+X+yeZGdqWuK/vyfZWwm/2Jy5qCuT2bTskn/btfA2Tcqy3q31YRC2hIuK75bebbQ\n"
    "UyaUcU/wxOVwjYNppByDbpJWNYC2IDDBmftChiD0dDkSF673OLqE2+d/gevxOmon\n"
    "iUrDwhlkVMPPJlbXic09oUbPK6TMR0sLrWsirQno8onO3ISrRJrsjZcK0QY3wi+I\n"
    "WRJqnEVmPt9UFskaGQ2axAr00876LpQ=\n"
    "-----END CERTIFICATE-----\n";

// Oeffentlicher Signierschluessel. Der private Schluessel bleibt beim Signieren.
const char kSignPub[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEOOAjt3UHBpxyvB+pMrKUU6dYp0hr\n"
    "vF96e5Y5izgvkBGLaYT4fqlU9SPZPPd/B0W+xpMoratIB/eglXxeMszMIg==\n"
    "-----END PUBLIC KEY-----\n";
