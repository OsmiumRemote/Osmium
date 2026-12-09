package com.osmium.osmium_mobile

import android.content.ClipData
import android.content.ClipDescription
import android.content.ClipboardManager
import android.content.ContentProvider
import android.content.ContentResolver
import android.content.ContentValues
import android.content.Context
import android.content.res.AssetFileDescriptor
import android.database.Cursor
import android.database.MatrixCursor
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.os.PersistableBundle
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.FileNotFoundException
import java.io.IOException
import java.io.OutputStream
import java.util.UUID
import java.util.concurrent.Executors

private const val REMOTE_MARKER = "org.osmium.clipboard.remote"
private const val STAGE_MARKER = "org.osmium.clipboard.stage"
private const val PNG = "image/png"
private const val PLAIN = ClipDescription.MIMETYPE_TEXT_PLAIN
private const val HTML = ClipDescription.MIMETYPE_TEXT_HTML
private const val MAX_BYTES = 64 * 1024 * 1024
private const val MAX_PIXELS = MAX_BYTES / 4
private const val INLINE_TEXT_CHARS = 64 * 1024
private val tokenPattern = Regex("[a-f0-9-]{36}")
private val representations = mapOf(PLAIN to "text.txt", HTML to "text.html", PNG to "image.png")
private val clipboardReader = Executors.newSingleThreadExecutor()
private val clipboardWriter = Executors.newSingleThreadExecutor()
// Clipboard publication and this reference are both confined to the main thread.
private var lastPublishedStage: File? = null

private fun clipboardDirectory(context: Context) = File(context.cacheDir, "session-clipboard")

internal class SessionClipboard(private val activity: MainActivity) {
    private val clipboard get() = activity.getSystemService(ClipboardManager::class.java)
    private var writeGeneration = 0L
    private var writingGeneration: Long? = null
    private var closed = false

    fun close() {
        closed = true
    }

    fun cancelPendingWrite() {
        writeGeneration++
    }

    fun revision(): Long? {
        if (closed || !activity.canAccessSessionClipboard()) return null
        val manager = clipboard ?: return null
        return try {
            val description = manager.primaryClipDescription
            if (description == null) 0L else description.timestamp.takeIf { it > 0 }
        } catch (_: RuntimeException) {
            null
        }
    }

    fun read(call: MethodCall, result: MethodChannel.Result) {
        val revision = revision()
        val expected = call.argument<Number>("expectedRevision")?.toLong()
        if (revision == null || revision == 0L || (expected != null && expected != revision)) {
            result.success(null)
            return
        }

        val manager = clipboard
        val clip = try {
            val description = manager?.primaryClipDescription
            if (manager == null || description == null || description.timestamp != revision ||
                description.extras?.getBoolean(REMOTE_MARKER) == true ||
                description.hasMimeType(ClipDescription.MIMETYPE_TEXT_URILIST) ||
                description.hasMimeType(ClipDescription.MIMETYPE_TEXT_INTENT) ||
                !(description.hasMimeType(PLAIN) || description.hasMimeType(HTML) ||
                    description.hasMimeType("image/*"))
            ) {
                null
            } else {
                manager.primaryClip
            }
        } catch (_: RuntimeException) {
            null
        }
        if (clip == null || clip.itemCount != 1 ||
            clip.description.timestamp != revision ||
            clip.description.extras?.getBoolean(REMOTE_MARKER) == true
        ) {
            result.success(null)
            return
        }
        val item = clip.getItemAt(0)
        if (item.intent != null) {
            result.success(null)
            return
        }
        val limit = byteLimit(call)
        val uri = item.uri
        if (uri == null) {
            val text = if (clip.description.hasMimeType(PLAIN)) item.text?.toString() else null
            val hasHtml = clip.description.hasMimeType(HTML)
            val html = if (hasHtml) item.htmlText else null
            val plainLength = text?.utf8LengthWithin(limit)
            val richLength = html?.utf8LengthWithin(limit - (plainLength ?: 0))
            val usable = plainLength != null &&
                (if (hasHtml) (richLength ?: 0) > 0 else plainLength > 0)
            val data = if (text != null && usable) {
                buildMap<String, Any> {
                    put("revision", revision)
                    put("text", text)
                    if (html != null) put("html", html)
                }
            } else null
            result.success(data?.takeIf { revision() == revision })
            return
        }

        // Generic file/URI offers never fall back to text or image. Accept only
        // image representations explicitly advertised by a content provider.
        if (uri.scheme != ContentResolver.SCHEME_CONTENT ||
            uri.authority == "${activity.packageName}.session-clipboard" ||
            item.text != null || item.htmlText != null ||
            (0 until clip.description.mimeTypeCount).any {
                !clip.description.getMimeType(it).startsWith("image/")
            } ||
            DocumentsContract.isDocumentUri(activity, uri) || DocumentsContract.isTreeUri(uri)
        ) {
            result.success(null)
            return
        }
        clipboardReader.execute {
            val image = try {
                val bytes = activity.contentResolver.openTypedAssetFileDescriptor(uri, "image/*", null)
                    ?.use { descriptor ->
                        if (descriptor.length > limit) null
                        else descriptor.createInputStream().use { stream ->
                            val output = ByteArrayOutputStream()
                            val buffer = ByteArray(16 * 1024)
                            var count = stream.read(buffer)
                            while (count > 0 && count <= limit - output.size()) {
                                output.write(buffer, 0, count)
                                count = stream.read(buffer)
                            }
                            if (count < 0 && output.size() > 0) output.toByteArray() else null
                        }
                    }
                bytes?.let { normalizeImage(it, limit) }
            } catch (_: Exception) {
                null
            }
            activity.runOnUiThread {
                result.success(if (image != null && revision() == revision) {
                    mapOf("revision" to revision, "image" to image)
                } else null)
            }
        }
    }

    fun write(call: MethodCall, result: MethodChannel.Result) {
        val expected = call.argument<Number>("expectedRevision")?.toLong()
        val type = call.argument<String>("type")
        val generation = writeGeneration
        if (expected == null || revision() != expected || writingGeneration == generation ||
            (type != "text" && type != "html" && type != "image")
        ) {
            result.success(false)
            return
        }
        val limit = byteLimit(call)
        val text = call.argument<String>("text")
        val html = call.argument<String>("html")
        val image = call.argument<ByteArray>("image")
        writingGeneration = generation
        clipboardWriter.execute {
            var staged: File? = null
            val clip = try {
                when (type) {
                    "image" -> {
                        if (image == null || image.size > limit || !validPng(image)) {
                            null
                        } else {
                            val directory = newStage()
                            staged = directory
                            File(directory, representations.getValue(PNG)).writeBytes(image)
                            stagedClip(directory, arrayOf(PNG))
                        }
                    }
                    else -> {
                        val rich = html?.takeIf { type == "html" }
                        val plainLength = text?.utf8LengthWithin(limit)
                        val richLength = rich?.utf8LengthWithin(limit - (plainLength ?: 0))
                        when {
                            text == null || plainLength == null -> null
                            type == "text" && plainLength == 0 -> null
                            type == "html" && (rich == null || richLength == null || richLength == 0) -> null
                            text.length + (rich?.length ?: 0) <= INLINE_TEXT_CHARS -> {
                                if (rich == null) ClipData.newPlainText("Osmium", text)
                                else ClipData.newHtmlText("Osmium", text, rich)
                            }
                            else -> {
                                val directory = newStage()
                                staged = directory
                                File(directory, representations.getValue(PLAIN)).bufferedWriter().use { it.write(text) }
                                if (rich != null) {
                                    File(directory, representations.getValue(HTML)).bufferedWriter().use { it.write(rich) }
                                }
                                stagedClip(directory, if (rich == null) arrayOf(PLAIN) else arrayOf(PLAIN, HTML))
                            }
                        }
                    }
                }
            } catch (_: Exception) {
                null
            }

            activity.runOnUiThread {
                val manager = clipboard
                val directory = staged
                var oldStage: File? = null
                val written = if (clip != null && manager != null &&
                    generation == writeGeneration && revision() == expected
                ) {
                    try {
                        val previous = manager.primaryClipDescription?.extras
                            ?.getString(STAGE_MARKER)?.takeIf(tokenPattern::matches)
                            ?.let { File(clipboardDirectory(activity), it) }
                        clip.description.extras = PersistableBundle().apply {
                            putBoolean(REMOTE_MARKER, true)
                            if (directory != null) putString(STAGE_MARKER, directory.name)
                        }
                        if (revision() == expected) {
                            manager.setPrimaryClip(clip)
                            oldStage = lastPublishedStage ?: previous
                            lastPublishedStage = directory
                            true
                        } else false
                    } catch (_: RuntimeException) {
                        false
                    }
                } else false
                val discard = if (written) oldStage else directory
                if (discard != null) clipboardWriter.execute { discardStage(discard) }
                if (writingGeneration == generation) writingGeneration = null
                result.success(written)
            }
        }
    }

    private fun byteLimit(call: MethodCall): Int =
        call.argument<Number>("maxBytes")?.toInt()?.coerceIn(1, MAX_BYTES) ?: MAX_BYTES

    private fun newStage(): File {
        val directory = File(clipboardDirectory(activity), UUID.randomUUID().toString())
        if (!directory.mkdirs()) throw IOException("Unable to stage clipboard content")
        return directory
    }

    private fun discardStage(directory: File) {
        if (!tokenPattern.matches(directory.name)) return
        for (name in representations.values) File(directory, name).delete()
        directory.delete()
    }

    private fun stagedClip(directory: File, types: Array<String>): ClipData {
        val uri = Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT)
            .authority("${activity.packageName}.session-clipboard")
            .appendPath(directory.name)
            .build()
        return ClipData("Osmium", types, ClipData.Item(uri))
    }

    private fun imageBounds(bytes: ByteArray): BitmapFactory.Options? {
        val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(bytes, 0, bytes.size, options)
        if (options.outWidth <= 0 || options.outHeight <= 0 ||
            options.outWidth.toLong() * options.outHeight > MAX_PIXELS
        ) return null
        return options
    }

    private fun validPng(bytes: ByteArray): Boolean =
        bytes.isNotEmpty() && imageBounds(bytes)?.outMimeType == PNG

    private fun normalizeImage(bytes: ByteArray, limit: Int): ByteArray? {
        if (imageBounds(bytes) == null) return null
        val bitmap = BitmapFactory.decodeByteArray(bytes, 0, bytes.size) ?: return null
        try {
            val buffer = ByteArrayOutputStream()
            val stream = object : OutputStream() {
                override fun write(value: Int) {
                    if (buffer.size() >= limit) throw IOException("Clipboard image too large")
                    buffer.write(value)
                }
                override fun write(bytes: ByteArray, offset: Int, length: Int) {
                    if (length > limit - buffer.size()) throw IOException("Clipboard image too large")
                    buffer.write(bytes, offset, length)
                }
            }
            return if (bitmap.compress(Bitmap.CompressFormat.PNG, 100, stream)) buffer.toByteArray() else null
        } finally {
            bitmap.recycle()
        }
    }
}

private fun String.utf8LengthWithin(limit: Int): Int? {
    if (length > limit) return null
    var bytes = 0
    var index = 0
    while (index < length) {
        val char = this[index++]
        bytes += when {
            char.code < 0x80 -> 1
            char.code < 0x800 -> 2
            char.isHighSurrogate() && index < length && this[index].isLowSurrogate() -> {
                index++
                4
            }
            char.isSurrogate() -> 1
            else -> 3
        }
        if (bytes > limit) return null
    }
    return bytes
}

/** Lets Android grant access to exactly one published clipboard item. */
class SessionClipboardProvider : ContentProvider() {
    override fun onCreate() = true

    private fun files(uri: Uri): Map<String, File> {
        val app = context ?: return emptyMap()
        val token = uri.pathSegments.singleOrNull() ?: return emptyMap()
        if (!tokenPattern.matches(token)) return emptyMap()
        val directory = File(clipboardDirectory(app), token)
        return representations.mapValues { (_, name) -> File(directory, name) }.filterValues { it.isFile }
    }

    override fun getType(uri: Uri): String? = files(uri).keys.firstOrNull()

    override fun getStreamTypes(uri: Uri, mimeTypeFilter: String): Array<String>? =
        files(uri).keys.filter { ClipDescription.compareMimeTypes(it, mimeTypeFilter) }
            .takeIf { it.isNotEmpty() }?.toTypedArray()

    override fun openFile(uri: Uri, mode: String): ParcelFileDescriptor {
        if (mode != "r") throw FileNotFoundException()
        val file = files(uri).values.firstOrNull() ?: throw FileNotFoundException()
        return ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY)
    }

    override fun openTypedAssetFile(uri: Uri, mimeTypeFilter: String, opts: Bundle?): AssetFileDescriptor {
        val file = files(uri).entries.firstOrNull {
            ClipDescription.compareMimeTypes(it.key, mimeTypeFilter)
        }?.value ?: throw FileNotFoundException()
        return AssetFileDescriptor(ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY), 0, file.length())
    }

    override fun query(
        uri: Uri, projection: Array<out String>?, selection: String?,
        selectionArgs: Array<out String>?, sortOrder: String?
    ): Cursor? {
        val file = files(uri).values.firstOrNull() ?: return null
        val columns = projection ?: arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE)
        return MatrixCursor(columns).apply {
            addRow(columns.map {
                when (it) {
                    OpenableColumns.DISPLAY_NAME -> file.name
                    OpenableColumns.SIZE -> file.length()
                    else -> null
                }
            })
        }
    }

    override fun insert(uri: Uri, values: ContentValues?): Uri? = throw UnsupportedOperationException()
    override fun update(uri: Uri, values: ContentValues?, selection: String?, args: Array<out String>?): Int =
        throw UnsupportedOperationException()
    override fun delete(uri: Uri, selection: String?, args: Array<out String>?): Int =
        throw UnsupportedOperationException()
}
