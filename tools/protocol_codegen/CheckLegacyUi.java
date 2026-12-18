import io.netty.buffer.ByteBuf;
import io.netty.buffer.ByteBufUtil;
import io.netty.buffer.Unpooled;
import org.cloudburstmc.protocol.bedrock.codec.BedrockCodec;
import org.cloudburstmc.protocol.bedrock.codec.BedrockCodecHelper;
import org.cloudburstmc.protocol.bedrock.codec.v924.Bedrock_v924;
import org.cloudburstmc.protocol.bedrock.codec.v944.Bedrock_v944;
import org.cloudburstmc.protocol.bedrock.codec.v975.Bedrock_v975;
import org.cloudburstmc.protocol.bedrock.codec.v1001.Bedrock_v1001;
import org.cloudburstmc.protocol.bedrock.data.PacketRecipient;
import org.cloudburstmc.protocol.bedrock.packet.BedrockPacket;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;

class CheckLegacyUi {
    private final BedrockCodec codec;
    private final BedrockCodecHelper helper;

    private CheckLegacyUi(BedrockCodec codec) {
        this.codec = codec;
        this.helper = codec.createHelper();
    }

    private void check(int id, PacketRecipient recipient, String source, String sample) throws IOException {
        Path path = Path.of(source + "." + sample);
        // An unregistered packet would otherwise round-trip as opaque UnknownPacket bytes.
        if (codec.getPacketDefinition(id) == null) {
            throw new AssertionError("Missing Cloudburst definition for #" + id + " " + path);
        }
        byte[] body = Files.readAllBytes(path);
        ByteBuf input = Unpooled.wrappedBuffer(body);
        ByteBuf output = Unpooled.buffer();
        try {
            BedrockPacket packet = codec.tryDecode(helper, input, id, recipient);
            if (input.isReadable()) {
                throw new AssertionError(path + " left " + input.readableBytes() + " unread bytes");
            }
            codec.tryEncode(helper, output, packet);
            byte[] encoded = ByteBufUtil.getBytes(output);
            int mismatch = Arrays.mismatch(body, encoded);
            if (mismatch != -1) {
                throw new AssertionError(path + " changed at byte " + mismatch);
            }
            if (recipient == PacketRecipient.SERVER) {
                Files.write(Path.of("cloudburst-" + codec.getProtocolVersion() + "." + sample), encoded);
            }
        } catch (RuntimeException e) {
            throw new IllegalStateException("v" + codec.getProtocolVersion() + " #" + id + " " + path, e);
        } finally {
            input.release();
            output.release();
        }
    }

    private void run() throws IOException {
        int version = codec.getProtocolVersion();
        String outgoing = "2225-to-" + version;
        check(330, PacketRecipient.CLIENT, outgoing, "store");
        check(333, PacketRecipient.CLIENT, outgoing, "show");
        check(334, PacketRecipient.CLIENT, outgoing, "close-all");
        check(335, PacketRecipient.CLIENT, outgoing, "reload");
        check(336, PacketRecipient.CLIENT, outgoing, "texture");
        // The older Go releases either omit this packet or use an incompatible LE32 control tag.
        for (int control = 0; control < 3; ++control) {
            check(332, PacketRecipient.SERVER, "1001-to-2225", "update-" + control);
        }
        if (version >= 944) {
            check(333, PacketRecipient.CLIENT, outgoing, "bound");
            check(334, PacketRecipient.CLIENT, outgoing, "close");
            for (int reason = 0; reason < 5; ++reason) {
                check(343, PacketRecipient.SERVER, version + "-to-2225", "reason-" + reason);
            }
        }
        System.out.printf("Cloudburst v%d: %d clientbound and %d serverbound bodies decoded and re-encoded byte-for-byte%n",
                version, version == 924 ? 5 : 7, version == 924 ? 3 : 8);
    }

    public static void main(String[] args) throws IOException {
        new CheckLegacyUi(Bedrock_v924.CODEC).run();
        new CheckLegacyUi(Bedrock_v944.CODEC).run();
        new CheckLegacyUi(Bedrock_v975.CODEC).run();
        new CheckLegacyUi(Bedrock_v1001.CODEC).run();
    }
}
