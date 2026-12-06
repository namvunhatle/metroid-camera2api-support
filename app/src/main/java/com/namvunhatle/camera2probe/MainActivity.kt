package com.namvunhatle.camera2probe

import android.Manifest
import android.app.Activity
import android.content.ContentValues
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.os.Handler
import android.os.Looper
import android.provider.MediaStore
import android.view.ViewGroup
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import org.json.JSONObject
import java.util.concurrent.Executors

class MainActivity : Activity() {

    private companion object {
        const val CAMERA_PERMISSION_REQUEST = 1
    }

    private val executor = Executors.newSingleThreadExecutor()
    private val mainThread = Handler(Looper.getMainLooper())

    private lateinit var status: TextView
    private lateinit var dumpButton: Button

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        dumpButton = Button(this).apply {
            text = getString(R.string.action_dump)
            setOnClickListener { runDump() }
        }
        status = TextView(this).apply {
            text = getString(R.string.status_idle)
            textSize = 13f
            setTextIsSelectable(true)
        }

        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(48, 96, 48, 48)
            addView(TextView(this@MainActivity).apply {
                text = getString(R.string.app_name)
                textSize = 22f
            })
            addView(dumpButton)
            addView(
                ScrollView(this@MainActivity).apply { addView(status) },
                LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f)
            )
        }
        setContentView(layout)

        if (checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED) {
            runDump()
        } else {
            status.text = getString(R.string.status_permission)
            requestPermissions(arrayOf(Manifest.permission.CAMERA), CAMERA_PERMISSION_REQUEST)
        }
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == CAMERA_PERMISSION_REQUEST) {
            runDump()
        }
    }

    private fun runDump() {
        dumpButton.isEnabled = false
        status.text = getString(R.string.status_dumping)
        executor.execute {
            val message = try {
                val json = CameraProbe.collect(applicationContext)
                val name = "camera2-${Build.DEVICE}-${System.currentTimeMillis()}.json"
                val location = saveToDownloads(name, json.toString(2))
                "Saved $location\n\n${summarize(json)}"
            } catch (e: Exception) {
                "Failed: ${e.stackTraceToString()}"
            }
            mainThread.post {
                status.text = message
                dumpButton.isEnabled = true
            }
        }
    }

    private fun saveToDownloads(name: String, content: String): String {
        val resolver = contentResolver
        val values = ContentValues().apply {
            put(MediaStore.Downloads.DISPLAY_NAME, name)
            put(MediaStore.Downloads.MIME_TYPE, "application/json")
            put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS)
            put(MediaStore.Downloads.IS_PENDING, 1)
        }
        val uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
            ?: throw IllegalStateException("MediaStore refused to create $name")
        resolver.openOutputStream(uri)?.use { it.write(content.toByteArray()) }
            ?: throw IllegalStateException("Could not open $uri")
        values.clear()
        values.put(MediaStore.Downloads.IS_PENDING, 0)
        resolver.update(uri, values, null, null)
        return "Download/$name"
    }

    private fun summarize(json: JSONObject): String {
        val cameras = json.getJSONArray("cameras")
        val lines = StringBuilder()
        for (i in 0 until cameras.length()) {
            val camera = cameras.getJSONObject(i)
            val level = camera.optJSONObject("characteristics")
                ?.optInt("android.info.supportedHardwareLevel", -1) ?: -1
            val physical = camera.optJSONArray("physicalCameraIds")?.toString() ?: "[]"
            lines.append("ID ${camera.optString("id")}: level $level, physical $physical\n")
        }
        return lines.toString().trimEnd()
    }
}
