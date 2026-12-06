package com.namvunhatle.camera2probe

import android.content.Context
import android.graphics.Rect
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.os.Build
import android.util.Range
import android.util.Rational
import android.util.Size
import android.util.SizeF
import org.json.JSONArray
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Reads Camera2 metadata for every camera ID and every physical camera ID behind a logical
 * camera. Read-only: it never opens a camera and requests no permission.
 */
object CameraProbe {

    private const val SCHEMA_VERSION = 1

    fun collect(context: Context): JSONObject {
        val manager = context.getSystemService(Context.CAMERA_SERVICE) as CameraManager
        val ids = manager.cameraIdList
        val cameras = JSONArray()
        for (id in ids) {
            cameras.put(dumpCamera(manager, id))
        }

        val device = JSONObject()
            .put("manufacturer", Build.MANUFACTURER)
            .put("model", Build.MODEL)
            .put("device", Build.DEVICE)
            .put("sdkInt", Build.VERSION.SDK_INT)
            .put("release", Build.VERSION.RELEASE)
            .put("fingerprint", Build.FINGERPRINT)

        return JSONObject()
            .put("schema", SCHEMA_VERSION)
            .put("generatedAt", SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ssXXX", Locale.US).format(Date()))
            .put("device", device)
            .put("cameraIds", JSONArray(ids.toList()))
            .put("cameras", cameras)
    }

    private fun dumpCamera(manager: CameraManager, id: String): JSONObject {
        val out = JSONObject().put("id", id)
        val characteristics = try {
            manager.getCameraCharacteristics(id)
        } catch (e: Exception) {
            return out.put("error", e.toString())
        }

        val physicalIds = characteristics.physicalCameraIds
        out.put("physicalCameraIds", JSONArray(physicalIds.toList()))
        out.put("capabilities", toJson(characteristics.get(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES)))
        out.put("streamConfigurations", streamConfigurations(characteristics))
        out.put("characteristics", allCharacteristics(characteristics))

        if (physicalIds.isNotEmpty()) {
            val physical = JSONObject()
            for (physicalId in physicalIds.sorted()) {
                val entry = try {
                    dumpPhysicalCamera(manager, physicalId)
                } catch (e: Exception) {
                    JSONObject().put("error", e.toString())
                }
                physical.put(physicalId, entry)
            }
            out.put("physicalCameras", physical)
        }
        return out
    }

    private fun dumpPhysicalCamera(manager: CameraManager, id: String): JSONObject {
        val characteristics = manager.getCameraCharacteristics(id)
        return JSONObject()
            .put("capabilities", toJson(characteristics.get(CameraCharacteristics.REQUEST_AVAILABLE_CAPABILITIES)))
            .put("streamConfigurations", streamConfigurations(characteristics))
            .put("characteristics", allCharacteristics(characteristics))
    }

    private fun allCharacteristics(characteristics: CameraCharacteristics): JSONObject {
        val out = JSONObject()
        for (key in characteristics.getKeys()) {
            val value = try {
                characteristics.get(key)
            } catch (e: Exception) {
                "error: $e"
            }
            out.put(key.name, toJson(value))
        }
        return out
    }

    private fun streamConfigurations(characteristics: CameraCharacteristics): JSONObject {
        val map = characteristics.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
            ?: return JSONObject()
        val formats = JSONObject()
        for (format in map.outputFormats) {
            formats.put(format.toString(), sizesJson(map.getOutputSizes(format)))
        }

        val inputs = JSONObject()
        for (format in map.inputFormats ?: IntArray(0)) {
            val validOutputs = map.getValidOutputFormatsForInput(format)
                ?.map { it.toString() } ?: emptyList<String>()
            inputs.put(format.toString(), JSONObject()
                .put("sizes", sizesJson(map.getInputSizes(format)))
                .put("validOutputFormats", JSONArray(validOutputs)))
        }

        return JSONObject()
            .put("outputFormats", formats)
            .put("inputFormats", inputs)
            .put("highSpeedVideoSizes", sizesJson(map.highSpeedVideoSizes))
            .put("highSpeedVideoFpsRanges", toJson(map.highSpeedVideoFpsRanges))
    }

    private fun sizesJson(sizes: Array<Size>?): JSONArray =
        JSONArray(sizes?.map { "${it.width}x${it.height}" } ?: emptyList<String>())

    private fun toJson(value: Any?): Any = when (value) {
        null -> JSONObject.NULL
        is JSONObject, is JSONArray -> value
        is Int, is Long, is Float, is Double, is Boolean, is String -> value
        is IntArray -> JSONArray(value.toList())
        is LongArray -> JSONArray(value.toList())
        is FloatArray -> JSONArray(value.toList())
        is DoubleArray -> JSONArray(value.toList())
        is BooleanArray -> JSONArray(value.toList())
        is ByteArray -> JSONArray(value.toList())
        is Array<*> -> JSONArray(value.map { toJson(it) })
        is Rect -> value.flattenToString()
        is Range<*> -> "${value.lower}..${value.upper}"
        is Rational -> "${value.numerator}/${value.denominator}"
        is Size -> "${value.width}x${value.height}"
        is SizeF -> "${value.width}x${value.height}"
        else -> value.toString()
    }
}
