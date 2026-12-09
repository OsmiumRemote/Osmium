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
import java.util.UUID
import java.util.concurrent.Executors

private const val REMOTE_MARKER = "org.osmium.clipboard.remote"
private const val STAGE_MARKER = "org.osmium.clipboard.stage"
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
    "application/x-java-file-list",
    "application/x-kde-cutselection",
    "application/x-moz-file",
    "inode/directory",
    "x-special/gnome-copied-files",
)
private val legacyStageNames = mapOf(PLAIN to "text.txt", HTML to "text.html", "image/png" to "image.png")
private val clipboardReader = Executors.newSingleThreadExecutor()
private val clipboardWriter = Executors.newSingleThreadExecutor()
// Clipboard publication and this reference are both confined to the main thread.
private var lastPublishedStage: File? = null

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

    fun supportedFormats(call: MethodCall): List<String> {
        val formats = (call.arguments as? Map<*, *>)?.get("formats") as? List<*> ?: return emptyList()
        if (formats.size > MAX_FORMATS) return emptyList()
        return formats.filterIsInstance<String>().mapNotNull(String::concreteMimeType).distinct()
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
        val raw = args?.get("rawFormats") == true
        val describe = raw && args["describeFormats"] == true
        val requested = if (raw && args.containsKey("requestedFormats")) {
            val ids = requestedFormatIds(args["requestedFormats"])
            if (describe || ids == null) {
                result.success(null)
                return
            }
            ids
        } else null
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
            val types = inline.keys + uriTypes
            val openStream: (String) -> AssetFileDescriptor? = { type ->
                uri?.let { activity.contentResolver.openTypedAssetFileDescriptor(it, type, null) }
            }
            return if (describe) {
                val sizes = describeFormats(types, inline, uriTypes, limit, openStream)
                if (sizes.values.none { it > 0 }) null else mapOf("revision" to revision, "formatSizes" to sizes)
            } else {
                val formats = loadFormats(requested ?: types, inline, uriTypes, limit, raw, openStream)
                    ?: return null
                when {
                    requested != null -> mapOf("revision" to revision, "formats" to formats)
                    HTML in offered && HTML !in formats -> null
                    else -> readResult(revision, raw, formats)
                }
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

    private fun readResult(revision: Long, raw: Boolean, formats: Map<String, ByteArray>): Map<String, Any>? {
        if (formats.values.none { it.isNotEmpty() }) return null
        if (raw) return mapOf("revision" to revision, "formats" to formats)
        val plain = (formats[UTF8_PLAIN] ?: formats[PLAIN])?.strictUtf8() ?: return null
        val richBytes = formats[HTML]
        if (richBytes == null) {
            return if (plain.isEmpty()) null else mapOf("revision" to revision, "text" to plain)
        }
        val html = richBytes.strictUtf8()?.takeIf { it.isNotEmpty() } ?: return null
        return mapOf("revision" to revision, "text" to plain, "html" to html)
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
        val generation = writeGeneration
        if (args == null || expected == null || revision() != expected || writingGeneration == generation) {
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

    private fun writeFormats(args: Map<*, *>, limit: Int): Map<String, ByteArray>? {
        val formats = linkedMapOf<String, ByteArray>()
        if (args.containsKey("formats")) {
            val received = args["formats"] as? Map<*, *> ?: return null
            if (received.size !in 1..MAX_FORMATS) return null
            var remaining = limit
            for ((key, value) in received) {
                val type = (key as? String)?.concreteMimeType() ?: return null
                val data = value as? ByteArray ?: return null
                if (type in formats || data.size > remaining) return null
                formats[type] = data
                remaining -= data.size
            }
        } else {
            val type = args["type"] as? String
            if (type != "text" && type != "html") return null
            val plain = args["text"] as? String ?: return null
            if (!addNativeText(formats, PLAIN, plain, limit)) return null
            if (type == "html") {
                val html = (args["html"] as? String)?.takeIf(String::isNotEmpty) ?: return null
                if (!addNativeText(formats, HTML, html, limit)) return null
            }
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
    (args?.get("maxBytes") as? Number)?.toLong()?.coerceIn(1, MAX_BYTES.toLong())?.toInt() ?: MAX_BYTES

private fun requestedFormatIds(value: Any?): Set<String>? {
    val values = value as? List<*> ?: return null
    if (values.size !in 1..MAX_FORMATS) return null
    val requested = linkedSetOf<String>()
    for (entry in values) {
        val type = (entry as? String)?.concreteMimeType() ?: return null
        if (!requested.add(type)) return null
    }
    return requested
}

private fun describeFormats(
    types: Set<String>, inline: Map<String, CharSequence>, uriTypes: List<String>, limit: Int,
    openStream: (String) -> AssetFileDescriptor?,
): Map<String, Int> = buildMap {
    for (type in types) {
        if (size == MAX_FORMATS) break
        val length = if (type in uriTypes) {
            try {
                openStream(type)?.use { descriptor ->
                    val length = descriptor.length
                    when {
                        length > limit -> null
                        length >= 0 -> length.toInt()
                        else -> descriptor.createInputStream().use { it.countWithin(limit) }
                    }
                }
            } catch (_: Exception) {
                null
            }
        } else {
            inline[type]?.utf8LengthWithin(limit)
        }
        if (length != null) put(type, length)
    }
}

private fun loadFormats(
    types: Set<String>, inline: Map<String, CharSequence>, uriTypes: List<String>, limit: Int, raw: Boolean,
    openStream: (String) -> AssetFileDescriptor?,
): Map<String, ByteArray>? {
    var remaining = limit
    val formats = linkedMapOf<String, ByteArray>()
    for (type in types) {
        if (!raw && type != PLAIN && type != UTF8_PLAIN && type != HTML) continue
        if (formats.size == MAX_FORMATS) return null
        val text = inline[type]
        val data = if (type in uriTypes && (raw || text == null)) {
            openStream(type)?.use { descriptor ->
                if (descriptor.length > remaining) null
                else descriptor.createInputStream().use { it.readWithin(remaining) }
            }
        } else {
            text?.utf8BytesWithin(remaining)
        } ?: return null
        remaining -= data.size
        formats[type] = data
    }
    return formats
}

private fun InputStream.readWithin(limit: Int): ByteArray? {
    val output = ByteArrayOutputStream()
    return if (readChunksWithin(limit, output::write) != null) output.toByteArray() else null
}

private fun InputStream.countWithin(limit: Int): Int? = readChunksWithin(limit) { _, _, _ -> }

private inline fun InputStream.readChunksWithin(limit: Int, consume: (ByteArray, Int, Int) -> Unit): Int? {
    val buffer = ByteArray(16 * 1024)
    var length = 0
    while (true) {
        val count = read(buffer, 0, minOf(buffer.size, limit - length + 1))
        if (count < 0) return length
        if (count == 0 || count > limit - length) return null
        consume(buffer, 0, count)
        length += count
    }
}

private fun ByteArray.strictUtf8(): String? = try {
    decodeToString(throwOnInvalidSequence = true)
} catch (_: java.nio.charset.CharacterCodingException) {
    null
}

private fun addNativeText(
    formats: MutableMap<String, ByteArray>, type: String, text: String, limit: Int,
): Boolean {
    val remaining = limit - formats.values.sumOf(ByteArray::size)
    formats[type] = text.utf8BytesWithin(remaining) ?: return false
    return true
}

private fun CharSequence.utf8BytesWithin(limit: Int): ByteArray? {
    if (utf8LengthWithin(limit) == null) return null
    return try {
        toString().encodeToByteArray(throwOnInvalidSequence = true).takeIf { it.size <= limit }
    } catch (_: java.nio.charset.CharacterCodingException) {
        null
    }
}

private fun CharSequence.utf8LengthWithin(limit: Int): Int? {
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
            char.isSurrogate() -> return null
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
