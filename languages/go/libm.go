// Added to every Go plugin by the build (cmake/BuildGo.cmake). You do not need to touch this.
//
// TinyGo turns math.Sin and friends into calls of C's maths library, which its wasm-unknown
// target does not have. Go's own implementations answer to those names here.
package main

import _ "unsafe" // for go:linkname

//go:linkname goSin math.sin
func goSin(x float64) float64

//go:linkname goCos math.cos
func goCos(x float64) float64

//go:linkname goTan math.tan
func goTan(x float64) float64

//go:linkname goAsin math.asin
func goAsin(x float64) float64

//go:linkname goAcos math.acos
func goAcos(x float64) float64

//go:linkname goAtan math.atan
func goAtan(x float64) float64

//go:linkname goAtan2 math.atan2
func goAtan2(y, x float64) float64

//go:linkname goSinh math.sinh
func goSinh(x float64) float64

//go:linkname goCosh math.cosh
func goCosh(x float64) float64

//go:linkname goTanh math.tanh
func goTanh(x float64) float64

//export sin
func cSin(x float64) float64 { return goSin(x) }

//export cos
func cCos(x float64) float64 { return goCos(x) }

//export tan
func cTan(x float64) float64 { return goTan(x) }

//export asin
func cAsin(x float64) float64 { return goAsin(x) }

//export acos
func cAcos(x float64) float64 { return goAcos(x) }

//export atan
func cAtan(x float64) float64 { return goAtan(x) }

//export atan2
func cAtan2(y, x float64) float64 { return goAtan2(y, x) }

//export sinh
func cSinh(x float64) float64 { return goSinh(x) }

//export cosh
func cCosh(x float64) float64 { return goCosh(x) }

//export tanh
func cTanh(x float64) float64 { return goTanh(x) }
