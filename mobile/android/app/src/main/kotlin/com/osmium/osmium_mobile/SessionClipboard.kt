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
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.os.PersistableBundle
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import android.webkit.MimeTypeMap
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.FileNotFoundException
import java.io.IOException
import java.io.InputStream
import java.util.Base64
import java.util.UUID
import java.util.concurrent.Executors

private const val REMOTE_MARKER = "org.osmium.clipboard.remote"
private const val STAMP_MARKER = "org.osmium.clipboard.stamp"
private const val STAGE_MARKER = "org.osmium.clipboard.stage"
private const val STAMP_BYTES = 32
private const val ENCODED_STAMP_LENGTH = 44
private const val SOURCE_OFFSET = 8
private const val SOURCE_BYTES = 16
private const val PLAIN = ClipDescription.MIMETYPE_TEXT_PLAIN
private const val UTF8_PLAIN = "text/plain;charset=utf-8"
private const val HTML = ClipDescription.MIMETYPE_TEXT_HTML
private const val MAX_BYTES = 64 * 1024 * 1024
private const val INLINE_TEXT_CHARS = 64 * 1024
private const val MAX_FORMATS = 64
private const val MAX_MIME_LENGTH = 255
private const val REPRESENTATION_INDEX = "types"
private val tokenPattern = Regex("[a-f0-9-]{36}")
private const val MIME_TOKEN = "[A-Za-z0-9!#$%&'+.^_`|~-]+"
private val mimePattern = Regex("""$MIME_TOKEN/$MIME_TOKEN(?:; *$MIME_TOKEN *= *(?:$MIME_TOKEN|"[^"]*") *)*""")
private val fileMimeTypes = setOf(
    ClipDescription.MIMETYPE_TEXT_URILIST,
    ClipDescription.MIMETYPE_TEXT_INTENT,
    "application/octet-stream",
    "application/vnd.portal.files",
    "application/vnd.portal.filetransfer",
    "application/x-file-list",
    "application/x-file-promise",
    "application/x-gnome-copied-files",
    "application/x-java-file-list",
    "application/x-kde-cutselection",
    "application/x-kde-urilist",
    "application/x-kde4-urilist",
    "application/x-moz-file",
    "application/x-qt-windows-mime",
    "application/x-windows-file-drop",
    "inode/directory",
    "x-special/gnome-copied-files",
)
private val legacyStageNames = mapOf(PLAIN to "text.txt", HTML to "text.html", "image/png" to "image.png")
private val clipboardReader = Executors.newSingleThreadExecutor()
private val clipboardWriter = Executors.newSingleThreadExecutor()
private data class PublishedClipboard(val stamp: String, val revision: Long?, val stage: File?) {
    fun matches(revision: Long, stamp: String?): Boolean = this.revision == revision && this.stamp == stamp
}

// Clipboard publication and deferred clearing are both confined to the main thread.
private var publishedClipboard: PublishedClipboard? = null
private var pendingClear: PublishedClipboard? = null

private fun clipboardDirectory(context: Context) = File(context.cacheDir, "session-clipboard")

private fun String.baseMimeType(): String = substringBefore(';').trim().lowercase()

private fun String.isFileMimeType(): Boolean =
    baseMimeType().let {
        it in fileMimeTypes || it.startsWith("vnd.android.cursor.dir/") ||
            it.startsWith("vnd.android.document/")
    }

private fun String.concreteMimeType(): String? = takeIf {
    it.length <= MAX_MIME_LENGTH && it.all { c -> c in ' '..'~' } &&
        mimePattern.matches(it) && !it.isFileMimeType()
}

private fun representationFile(directory: File, index: Int) = File(directory, "representation-$index")

private fun defaultMimeOrder(types: Set<String>): List<String> = types.sortedBy { it != PLAIN }

private fun <T : Any> Map<String, T>.withPlainFallback(): Map<String, T> {
    val plain = get(UTF8_PLAIN) ?: return this
    if (PLAIN in this || size == MAX_FORMATS) return this
    return linkedMapOf(PLAIN to plain).apply { putAll(this@withPlainFallback) }
}

private fun storeRepresentations(directory: File, formats: Map<String, ByteArray>) {
    val types = defaultMimeOrder(formats.keys)
    types.forEachIndexed { index, type ->
        representationFile(directory, index).writeBytes(formats.getValue(type))
    }
    File(directory, REPRESENTATION_INDEX).writeText(types.joinToString("\n"))
}

private fun storedRepresentations(directory: File): Map<String, File> {
    val indexFile = File(directory, REPRESENTATION_INDEX)
    if (!indexFile.isFile) {
        return legacyStageNames.mapValues { (_, name) -> File(directory, name) }.filterValues(File::isFile)
    }
    if (indexFile.length() > MAX_FORMATS * (MAX_MIME_LENGTH + 1)) return emptyMap()
    val types = try {
        indexFile.readLines()
    } catch (_: IOException) {
        return emptyMap()
    }
    if (types.size !in 1..MAX_FORMATS || types.toSet().size != types.size ||
        types.any { it.concreteMimeType() != it }
    ) return emptyMap()
    return types.withIndex().associate { (index, type) ->
        type to representationFile(directory, index)
    }.filterValues(File::isFile).withPlainFallback()
}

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

    fun clearSource(call: MethodCall): Boolean {
        val source = clipboardSourceArgument(call) ?: return false
        val current = publishedClipboard
        if (current?.revision != null && stampMatchesSource(current.stamp, source)) {
            pendingClear = current
            clearWhenForeground()
        }
        return true
    }

    fun sourceConnected(call: MethodCall): Boolean {
        val source = clipboardSourceArgument(call) ?: return false
        if (pendingClear?.let { stampMatchesSource(it.stamp, source) } == true) pendingClear = null
        return true
    }

    fun clearWhenForeground() {
        if (closed || !activity.canAccessSessionClipboard()) return
        val expected = pendingClear ?: return
        if (publishedClipboard !== expected) {
            pendingClear = null
            return
        }
        val manager = clipboard ?: return
        try {
            val current = manager.primaryClipDescription ?: return
            if (!expected.matches(current.timestamp, current.remoteStamp())) {
                pendingClear = null
                return
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                manager.clearPrimaryClip()
            } else {
                manager.setPrimaryClip(ClipData.newPlainText("Osmium", ""))
            }
            val after = manager.primaryClipDescription
            if (after != null && expected.matches(after.timestamp, after.remoteStamp())) return
            pendingClear = null
            publishedClipboard = null
            expected.stage?.let { stage -> clipboardWriter.execute { discardStage(stage) } }
        } catch (_: RuntimeException) {
            // The system may not have granted clipboard access to this window yet.
        }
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
        val args = call.arguments as? Map<*, *>
        val revision = revision()
        val expected = (args?.get("expectedRevision") as? Number)?.toLong()
        if (revision == null || revision == 0L || (expected != null && expected != revision)) {
            result.success(null)
            return
        }

        val manager = clipboard
        val clip = try {
            val description = manager?.primaryClipDescription
            if (manager == null || description == null || description.timestamp != revision ||
                description.extras?.getBoolean(REMOTE_MARKER) == true ||
                description.mimeTypeCount !in 1..MAX_FORMATS ||
                (0 until description.mimeTypeCount).any { description.getMimeType(it).isFileMimeType() }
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
        val describe = args?.get("describeFormats") == true
        val limit = byteLimit(args)
        val offered = (0 until clip.description.mimeTypeCount).map(clip.description::getMimeType)
        if (offered.size !in 1..MAX_FORMATS || offered.any(String::isFileMimeType)) {
            result.success(null)
            return
        }
        val uri = item.uri
        if (uri != null && !canReadUri(uri)) {
            result.success(null)
            return
        }
        val inline = buildMap<String, CharSequence> {
            if (PLAIN in offered || UTF8_PLAIN in offered) item.text?.let { put(UTF8_PLAIN, it) }
            if (HTML in offered) item.htmlText?.let { put(HTML, it) }
        }
        fun inspect(uriTypes: List<String>): Map<String, Any>? {
            if (HTML in offered && HTML !in inline && HTML !in uriTypes) return null
            return try {
                readRepresentations(revision, inline, uriTypes, limit, describe) { type ->
                    uri?.let { activity.contentResolver.openTypedAssetFileDescriptor(it, type, null) }
                }
            } catch (_: ClipboardTooLarge) {
                mapOf("revision" to revision, "tooLarge" to true)
            } catch (_: Exception) {
                null
            }
        }

        if (uri == null) {
            result.success(inspect(emptyList())?.takeIf { revision() == revision })
        } else {
            clipboardReader.execute {
                val data = try {
                    typedUriFormats(uri, offered)?.let(::inspect)
                } catch (_: Exception) {
                    null
                }
                activity.runOnUiThread {
                    result.success(data?.takeIf { revision() == revision })
                }
            }
        }
    }

    private fun canReadUri(uri: Uri): Boolean = try {
        val authority = uri.authority?.substringAfterLast('@')
        uri.scheme == ContentResolver.SCHEME_CONTENT && authority != null &&
            authority != "${activity.packageName}.session-clipboard" &&
            !DocumentsContract.isDocumentUri(activity, uri) && !DocumentsContract.isTreeUri(uri)
    } catch (_: RuntimeException) {
        false
    }

    private fun typedUriFormats(uri: Uri, offered: List<String>): List<String>? {
        // getType() alone also describes an ordinary file served by a
        // FileProvider. Require explicit typed streams for URI clipboard data.
        val streams = activity.contentResolver.getStreamTypes(uri, "*/*") ?: return null
        if (streams.size !in 1..MAX_FORMATS || streams.any(String::isFileMimeType)) return null
        return streams.filter { type ->
            type.concreteMimeType() != null && offered.any { it == type ||
                (it != "*/*" && it.endsWith("/*") && ClipDescription.compareMimeTypes(type, it))
            }
        }.distinct().takeIf { it.isNotEmpty() }
    }

    fun write(call: MethodCall, result: MethodChannel.Result) {
        val args = call.arguments as? Map<*, *>
        val expected = (args?.get("expectedRevision") as? Number)?.toLong()
        val stamp = (args?.get("stamp") as? ByteArray)?.let(::encodeClipboardStamp)
        val generation = writeGeneration
        if (args == null || expected == null || stamp == null ||
            revision() != expected || writingGeneration == generation
        ) {
            result.success(false)
            return
        }
        val limit = byteLimit(args)
        writingGeneration = generation
        clipboardWriter.execute {
            var staged: File? = null
            val clip = try {
                val formats = writeFormats(args, limit)
                if (formats == null) {
                    null
                } else {
                    inlineClip(formats) ?: run {
                        val directory = newStage()
                        staged = directory
                        stagedClip(directory, formats)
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
                            putString(STAMP_MARKER, stamp)
                            if (directory != null) putString(STAGE_MARKER, directory.name)
                        }
                        if (revision() == expected) {
                            manager.setPrimaryClip(clip)
                            oldStage = publishedClipboard?.stage ?: previous
                            pendingClear = null
                            val installedRevision = try {
                                manager.primaryClipDescription?.takeIf { it.remoteStamp() == stamp }
                                    ?.timestamp?.takeIf { it > 0 }
                            } catch (_: RuntimeException) {
                                null
                            }
                            publishedClipboard = PublishedClipboard(stamp, installedRevision, directory)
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

    private fun writeFormats(args: Map<*, *>, limit: Int): Map<String, ByteArray>? {
        val received = args["formats"] as? Map<*, *> ?: return null
        if (received.size !in 1..MAX_FORMATS) return null
        val formats = linkedMapOf<String, ByteArray>()
        var remaining = limit
        for ((key, value) in received) {
            val id = key as? String ?: return null
            val data = value as? ByteArray ?: return null
            if (id.isEmpty() || id.utf8LengthWithin(MAX_MIME_LENGTH) == null ||
                '\u0000' in id || data.size > remaining
            ) return null
            remaining -= data.size
            // Interchange carries the whole copy. Android only publishes its MIME representations.
            val type = id.concreteMimeType() ?: continue
            formats[type] = data
        }
        return formats.takeIf { it.values.any(ByteArray::isNotEmpty) }
    }

    private fun inlineClip(formats: Map<String, ByteArray>): ClipData? {
        if (formats.keys.any { it != PLAIN && it != UTF8_PLAIN && it != HTML } ||
            (PLAIN in formats && UTF8_PLAIN in formats) ||
            formats.values.sumOf(ByteArray::size) > INLINE_TEXT_CHARS
        ) return null
        val plain = (formats[UTF8_PLAIN] ?: formats[PLAIN])?.strictUtf8() ?: return null
        val rich = formats[HTML]
        val html = if (rich == null) null else rich.strictUtf8() ?: return null
        return if (html == null) ClipData.newPlainText("Osmium", plain)
        else ClipData.newHtmlText("Osmium", plain, html)
    }

    private fun newStage(): File {
        val directory = File(clipboardDirectory(activity), UUID.randomUUID().toString())
        if (!directory.mkdirs()) throw IOException("Unable to stage clipboard content")
        return directory
    }

    private fun discardStage(directory: File) {
        if (!tokenPattern.matches(directory.name)) return
        File(directory, REPRESENTATION_INDEX).delete()
        for (index in 0 until MAX_FORMATS) representationFile(directory, index).delete()
        for (name in legacyStageNames.values) File(directory, name).delete()
        directory.delete()
    }

    private fun stagedClip(directory: File, formats: Map<String, ByteArray>): ClipData {
        storeRepresentations(directory, formats)
        val uri = Uri.Builder().scheme(ContentResolver.SCHEME_CONTENT)
            .authority("${activity.packageName}.session-clipboard")
            .appendPath(directory.name)
            .build()
        return ClipData("Osmium", defaultMimeOrder(formats.withPlainFallback().keys).toTypedArray(), ClipData.Item(uri))
    }
}

private fun byteLimit(args: Map<*, *>?): Int =
    (args?.get("maxBytes") as? Number)?.toLong()?.coerceIn(0, MAX_BYTES.toLong())?.toInt() ?: MAX_BYTES

private fun ClipDescription.remoteStamp(): String? =
    extras?.takeIf { it.getBoolean(REMOTE_MARKER) }?.getString(STAMP_MARKER)

private fun clipboardSourceArgument(call: MethodCall): ByteArray? =
    ((call.arguments as? Map<*, *>)?.get("sourceUuid") as? ByteArray)
        ?.takeIf { it.size == SOURCE_BYTES && it.any { byte -> byte.toInt() != 0 } }

private fun encodeClipboardStamp(stamp: ByteArray): String? {
    if (stamp.size != STAMP_BYTES || stamp[7] < 0 ||
        (SOURCE_OFFSET until SOURCE_OFFSET + SOURCE_BYTES).none { stamp[it].toInt() != 0 }
    ) return null
    return Base64.getEncoder().encodeToString(stamp)
}

private fun stampMatchesSource(encoded: String, source: ByteArray): Boolean {
    if (encoded.length != ENCODED_STAMP_LENGTH || source.size != SOURCE_BYTES) return false
    val stamp = try {
        Base64.getDecoder().decode(encoded)
    } catch (_: IllegalArgumentException) {
        return false
    }
    return stamp.size == STAMP_BYTES && source.indices.all { source[it] == stamp[SOURCE_OFFSET + it] }
}

private class ClipboardTooLarge : Exception()

private fun readRepresentations(
    revision: Long, inline: Map<String, CharSequence>, uriTypes: List<String>, limit: Int, describe: Boolean,
    openStream: (String) -> AssetFileDescriptor?,
): Map<String, Any>? {
    val types = inline.keys + uriTypes
    if (types.size !in 1..MAX_FORMATS) return null
    var remaining = limit
    val sizes = linkedMapOf<String, Int>()
    val formats = linkedMapOf<String, ByteArray>()
    for (type in types) {
        val length = if (type in uriTypes) {
            openStream(type)?.use { descriptor ->
                val length = descriptor.length
                if (length > remaining) throw ClipboardTooLarge()
                if (describe && length >= 0) {
                    length.toInt()
                } else {
                    descriptor.createInputStream().use { stream ->
                        if (describe) {
                            stream.readChunksWithin(remaining) { _, _, _ -> }
                        } else {
                            val bytes = stream.readWithin(remaining)
                            formats[type] = bytes
                            bytes.size
                        }
                    }
                }
            }
        } else {
            val text = inline[type] ?: return null
            val length = text.utf8LengthWithin(remaining, signalOverflow = true) ?: return null
            if (!describe) {
                val bytes = text.toString().encodeToByteArray(throwOnInvalidSequence = true)
                if (bytes.size != length) return null
                formats[type] = bytes
            }
            length
        } ?: return null
        remaining -= length
        if (describe) sizes[type] = length
    }
    if (remaining == limit) return null
    return if (describe) mapOf("revision" to revision, "formatSizes" to sizes)
    else mapOf("revision" to revision, "formats" to formats)
}

private fun InputStream.readWithin(limit: Int): ByteArray {
    val output = ByteArrayOutputStream()
    readChunksWithin(limit, output::write)
    return output.toByteArray()
}

private inline fun InputStream.readChunksWithin(limit: Int, consume: (ByteArray, Int, Int) -> Unit): Int {
    val buffer = ByteArray(16 * 1024)
    var length = 0
    while (true) {
        val count = read(buffer, 0, minOf(buffer.size, limit - length + 1))
        if (count < 0) return length
        if (count == 0) throw IOException("Clipboard stream returned no data")
        if (count > limit - length) throw ClipboardTooLarge()
        consume(buffer, 0, count)
        length += count
    }
}

private fun ByteArray.strictUtf8(): String? = try {
    decodeToString(throwOnInvalidSequence = true)
} catch (_: java.nio.charset.CharacterCodingException) {
    null
}

private fun CharSequence.utf8LengthWithin(limit: Int, signalOverflow: Boolean = false): Int? {
    if (length > limit) {
        if (signalOverflow) throw ClipboardTooLarge()
        return null
    }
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
            char.isSurrogate() -> return null
            else -> 3
        }
        if (bytes > limit) {
            if (signalOverflow) throw ClipboardTooLarge()
            return null
        }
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
        return storedRepresentations(directory)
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
        val (type, file) = files(uri).entries.firstOrNull() ?: return null
        val extension = MimeTypeMap.getSingleton().getExtensionFromMimeType(type)
        val fileName = if (extension == null) "Osmium" else "Osmium.$extension"
        val columns = projection ?: arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE)
        return MatrixCursor(columns).apply {
            addRow(columns.map {
                when (it) {
                    OpenableColumns.DISPLAY_NAME -> fileName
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
