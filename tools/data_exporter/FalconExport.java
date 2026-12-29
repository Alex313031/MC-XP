// Exports Falcon's data tables from an installed copy of the game (see tools/export_data_tables.sh, which compiles and runs this
// against the game's own jar). Nothing of the game is in this file: it asks the running game for its blocks, shapes, items and
// models and writes what the client's loaders read:
//
//   model-states.json  facts.json  gameplay-facts.json  block-behaviours.json  cached-collision.nbt  movement-properties.nbt
//   creative-inventory.json  entity-models.json  items.json
//
// (registries.json, commands.json and biome-parameters/ are the game's own data generator reports; the script copies them.)
//
// Usage: FalconExport <reports dir of the game's data generator> <output dir>

import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import it.unimi.dsi.fastutil.doubles.DoubleList;
import java.io.BufferedWriter;
import java.io.IOException;
import java.io.Writer;
import java.lang.reflect.Field;
import java.lang.reflect.Modifier;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Collection;
import java.util.HashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Optional;
import java.util.Set;
import java.util.TreeMap;
import java.util.concurrent.ForkJoinPool;
import java.util.stream.Stream;
import net.minecraft.SharedConstants;
import net.minecraft.client.model.geom.LayerDefinitions;
import net.minecraft.client.model.geom.ModelLayerLocation;
import net.minecraft.client.model.geom.ModelPart;
import net.minecraft.client.model.geom.PartPose;
import net.minecraft.client.model.geom.builders.LayerDefinition;
import net.minecraft.commands.Commands;
import net.minecraft.core.BlockPos;
import net.minecraft.core.Direction;
import net.minecraft.core.Holder;
import net.minecraft.core.RegistryAccess;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.nbt.ByteArrayTag;
import net.minecraft.nbt.CompoundTag;
import net.minecraft.nbt.IntArrayTag;
import net.minecraft.nbt.ListTag;
import net.minecraft.nbt.LongArrayTag;
import net.minecraft.nbt.NbtIo;
import net.minecraft.nbt.NbtOps;
import net.minecraft.nbt.NbtUtils;
import net.minecraft.resources.ResourceKey;
import net.minecraft.server.Bootstrap;
import net.minecraft.server.WorldLoader;
import net.minecraft.server.packs.repository.PackRepository;
import net.minecraft.server.packs.repository.ServerPacksSource;
import net.minecraft.server.permissions.LevelBasedPermissionSet;
import net.minecraft.sounds.SoundEvent;
import net.minecraft.world.flag.FeatureFlags;
import net.minecraft.world.item.CreativeModeTab;
import net.minecraft.world.item.CreativeModeTabs;
import net.minecraft.world.item.Item;
import net.minecraft.world.item.ItemStack;
import net.minecraft.world.item.TooltipFlag;
import net.minecraft.world.level.EmptyBlockGetter;
import net.minecraft.world.level.WorldDataConfiguration;
import net.minecraft.world.level.block.Block;
import net.minecraft.world.level.block.FenceGateBlock;
import net.minecraft.world.level.block.sounds.BlockSoundSet;
import net.minecraft.world.level.block.state.BlockBehaviour;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.block.state.properties.IntegerProperty;
import net.minecraft.world.level.block.state.properties.Property;
import net.minecraft.world.level.material.Fluid;
import net.minecraft.world.phys.Vec3;
import net.minecraft.world.phys.shapes.DiscreteVoxelShape;
import net.minecraft.world.phys.shapes.VoxelShape;

public final class FalconExport {
    private static RegistryAccess.Frozen registries;
    private static final BlockPos ORIGIN = BlockPos.ZERO;

    public static void main(String[] args) throws Exception {
        if (args.length != 2) {
            System.err.println("usage: FalconExport <reports dir> <output dir>");
            System.exit(2);
        }
        final Path reports = Path.of(args[0]);
        final Path out = Path.of(args[1]);
        Files.createDirectories(out);

        SharedConstants.tryDetectVersion();
        Bootstrap.bootStrap();
        registries = loadGameData();

        step("model-states.json", () -> modelStates(out.resolve("model-states.json")));
        step("facts.json", () -> facts(out.resolve("facts.json")));
        step("gameplay-facts.json", () -> gameplayFacts(out.resolve("gameplay-facts.json")));
        step("block-behaviours.json", () -> blockBehaviours(out.resolve("block-behaviours.json")));
        step("cached-collision.nbt", () -> cachedCollision(out.resolve("cached-collision.nbt")));
        step("movement-properties.nbt", () -> movementProperties(out.resolve("movement-properties.nbt")));
        step("creative-inventory.json", () -> creativeInventory(out.resolve("creative-inventory.json")));
        step("entity-models.json", () -> entityModels(out.resolve("entity-models.json")));
        step("items.json", () -> items(reports.resolve("minecraft/components/item"), out.resolve("items.json")));
        System.out.println("FalconExport: done");
        System.out.flush();
        System.exit(0);  // (the game's worker threads would keep the JVM alive)
    }

    private interface Step {
        void run() throws Exception;
    }

    private static void step(String name, Step s) throws Exception {
        System.out.println("FalconExport: " + name);
        s.run();
    }

    // The game's data packs, loaded the way the game loads them when a world opens: afterwards the tags are bound to the
    // blocks and items and the data-driven registries (paintings, enchantments, block sound sets ...) are there.
    private static RegistryAccess.Frozen loadGameData() throws Exception {
        final PackRepository packs = ServerPacksSource.createVanillaTrustedRepository();
        final WorldLoader.InitConfig config = new WorldLoader.InitConfig(new WorldLoader.PackConfig(packs, WorldDataConfiguration.DEFAULT, false, true),
                                                                         Commands.CommandSelection.INTEGRATED, LevelBasedPermissionSet.GAMEMASTER);
        return WorldLoader
            .<Object, RegistryAccess.Frozen>load(config, context -> new WorldLoader.DataLoadOutput<>(new Object(), context.datapackDimensions()),
                                                 (resources, serverResources, layers, cookie) -> {
                                                     serverResources.updateComponentsAndStaticRegistryTags();
                                                     resources.close();
                                                     return layers.compositeAccess();
                                                 },
                                                 ForkJoinPool.commonPool(), ForkJoinPool.commonPool())
            .get();
    }

    // ------------------------------------------------------------------------------------------------------------
    // JSON text.

    private static String quote(String s) {
        final StringBuilder b = new StringBuilder(s.length() + 2).append('"');
        for (int i = 0; i < s.length(); ++i) {
            final char c = s.charAt(i);
            switch (c) {
                case '"' -> b.append("\\\"");
                case '\\' -> b.append("\\\\");
                case '\n' -> b.append("\\n");
                case '\r' -> b.append("\\r");
                case '\t' -> b.append("\\t");
                default -> {
                    if (c < 0x20) b.append(String.format("\\u%04x", (int) c));
                    else b.append(c);
                }
            }
        }
        return b.append('"').toString();
    }

    private static String num(double v) {
        if (Double.isNaN(v) || Double.isInfinite(v)) return "0.0";
        if (v == Math.rint(v) && Math.abs(v) < 1e15) return Long.toString((long) v) + ".0";
        final String s = Double.toString(v);
        return s;
    }

    private static String num(float v) {
        if (Float.isNaN(v) || Float.isInfinite(v)) return "0.0";
        if (v == Math.rint(v) && Math.abs(v) < 1e15f) return Long.toString((long) v) + ".0";
        return Float.toString(v);
    }

    private static BufferedWriter writer(Path path) throws IOException {
        return Files.newBufferedWriter(path, StandardCharsets.UTF_8);
    }

    private static String blockId(Block b) { return BuiltInRegistries.BLOCK.getKey(b).toString(); }
    private static String itemId(Item i) { return BuiltInRegistries.ITEM.getKey(i).toString(); }
    private static int stateId(BlockState s) { return Block.BLOCK_STATE_REGISTRY.getId(s); }

    // ------------------------------------------------------------------------------------------------------------
    // model-states.json: {"minecraft:oak_stairs":{"schema":{"facing":{"named":[...]},"age":{"integer":[0,7]}},"states":[{"facing":"north",...},...]},...}
    // The states are in the game's own order (the block's first state id onwards).

    @SuppressWarnings({"rawtypes", "unchecked"})
    private static void modelStates(Path path) throws IOException {
        final TreeMap<String, Block> sorted = new TreeMap<>();
        for (Block b : BuiltInRegistries.BLOCK) sorted.put(blockId(b), b);
        try (BufferedWriter w = writer(path)) {
            w.write('{');
            boolean firstBlock = true;
            for (Map.Entry<String, Block> e : sorted.entrySet()) {
                final Block block = e.getValue();
                if (!firstBlock) w.write(',');
                firstBlock = false;
                w.write(quote(e.getKey()) + ":{\"schema\":{");
                final Collection<Property<?>> props = block.getStateDefinition().getProperties();
                boolean first = true;
                for (Property p : props) {
                    if (!first) w.write(',');
                    first = false;
                    w.write(quote(p.getName()) + ":");
                    if (p instanceof IntegerProperty) {
                        int lo = Integer.MAX_VALUE, hi = Integer.MIN_VALUE;
                        for (Object v : p.getPossibleValues()) {
                            lo = Math.min(lo, (Integer) v);
                            hi = Math.max(hi, (Integer) v);
                        }
                        w.write("{\"integer\":[" + lo + "," + hi + "]}");
                    } else {
                        final List<String> names = new ArrayList<>();
                        for (Object v : p.getPossibleValues()) names.add(p.getName((Comparable) v));
                        names.sort(null);
                        w.write("{\"named\":[");
                        for (int i = 0; i < names.size(); ++i) w.write((i == 0 ? "" : ",") + quote(names.get(i)));
                        w.write("]}");
                    }
                }
                w.write("},\"states\":[");
                boolean firstState = true;
                for (BlockState state : block.getStateDefinition().getPossibleStates()) {
                    if (!firstState) w.write(',');
                    firstState = false;
                    w.write('{');
                    first = true;
                    for (Property p : props) {
                        if (!first) w.write(',');
                        first = false;
                        w.write(quote(p.getName()) + ":" + quote(p.getName(state.getValue(p))));
                    }
                    w.write('}');
                }
                w.write("]}");
            }
            w.write('}');
        }
    }

    // ------------------------------------------------------------------------------------------------------------
    // facts.json: {"states":[[name, text], ...], "defaults":{"minecraft:stone":1, ...}} (the client reads the defaults).

    private static void facts(Path path) throws IOException {
        try (BufferedWriter w = writer(path)) {
            w.write("{\"states\":[");
            final int n = Block.BLOCK_STATE_REGISTRY.size();
            for (int i = 0; i < n; ++i) {
                final BlockState s = Block.BLOCK_STATE_REGISTRY.byId(i);
                w.write((i == 0 ? "" : ",") + "[" + quote(blockId(s.getBlock())) + "," + s.isAir() + "," + quote(s.toString()) + "]");
            }
            w.write("],\"defaults\":{");
            boolean first = true;
            final TreeMap<String, Integer> defaults = new TreeMap<>();
            for (Block b : BuiltInRegistries.BLOCK) defaults.put(blockId(b), stateId(b.defaultBlockState()));
            for (Map.Entry<String, Integer> e : defaults.entrySet()) {
                w.write((first ? "" : ",") + quote(e.getKey()) + ":" + e.getValue());
                first = false;
            }
            w.write("}}");
        }
    }

    // ------------------------------------------------------------------------------------------------------------
    // gameplay-facts.json: one object per block state, in state id order.

    @SuppressWarnings({"rawtypes", "unchecked"})
    private static BlockSoundSet soundsOf(BlockState state) {
        try {
            final Optional<ResourceKey<BlockSoundSet>> key = state.getSounds();
            if (key.isEmpty()) return BlockSoundSet.EMPTY;
            final ResourceKey k = key.get();
            final Optional<Holder.Reference<BlockSoundSet>> holder = registries.lookupOrThrow(k.registryKey()).get(k);
            return holder.map(Holder::value).orElse(BlockSoundSet.EMPTY);
        } catch (Throwable t) {
            return BlockSoundSet.EMPTY;
        }
    }

    private static final String NO_SOUND = "minecraft:intentionally_empty";  // (the sound event the game itself plays for "nothing")

    private static String soundId(Optional<Holder<SoundEvent>> sound) {
        if (sound == null || sound.isEmpty()) return NO_SOUND;
        final Holder<SoundEvent> h = sound.get();
        final Optional<ResourceKey<SoundEvent>> key = h.unwrapKey();
        if (key.isPresent()) return key.get().identifier().toString();
        try {
            final Field f = SoundEvent.class.getDeclaredFields()[0];
            for (Field c : SoundEvent.class.getDeclaredFields()) {
                if (!Modifier.isStatic(c.getModifiers()) && c.getType().getSimpleName().equals("Identifier")) {
                    c.setAccessible(true);
                    return c.get(h.value()).toString();
                }
            }
            return f.getName();
        } catch (ReflectiveOperationException e) {
            return null;
        }
    }

    private static double tidy(double v) {
        // (taking a random offset off again leaves a rounding error in the last digits)
        return Math.rint(v * 1e9) / 1e9;
    }

    private static void gameplayFacts(Path path) throws IOException {
        try (BufferedWriter w = writer(path)) {
            w.write("{\"states\":[");
            final int n = Block.BLOCK_STATE_REGISTRY.size();
            for (int i = 0; i < n; ++i) {
                final BlockState s = Block.BLOCK_STATE_REGISTRY.byId(i);
                final Block block = s.getBlock();
                final StringBuilder b = new StringBuilder(2048);
                if (i != 0) b.append(',');
                b.append("{\"id\":").append(i);
                b.append(",\"emission\":").append(s.getLightEmission());
                b.append(",\"dampening\":").append(s.getLightDampening());
                b.append(",\"skylight_down\":").append(s.propagatesSkylightDown());
                b.append(",\"shape_occlusion\":").append(s.useShapeForLightOcclusion());
                b.append(",\"can_occlude\":").append(s.canOcclude());
                b.append(",\"solid_render\":").append(s.isSolidRender());
                b.append(",\"hardness\":").append(num(s.getDestroySpeed(EmptyBlockGetter.INSTANCE, ORIGIN)));
                b.append(",\"requires_tool\":").append(s.requiresCorrectToolForDrops());
                b.append(",\"replaceable\":").append(s.canBeReplaced());
                b.append(",\"random_ticks\":").append(s.isRandomlyTicking());
                b.append(",\"block_entity\":").append(s.hasBlockEntity());
                b.append(",\"render_shape\":").append(quote(s.getRenderShape().name()));
                b.append(",\"liquid\":").append(s.liquid());
                b.append(",\"ignited_by_lava\":").append(s.ignitedByLava());
                b.append(",\"push\":").append(quote(s.getPistonPushReaction().name()));
                b.append(",\"offset\":").append(s.hasOffsetFunction());
                boolean full = false;
                try {
                    full = s.isCollisionShapeFullBlock(EmptyBlockGetter.INSTANCE, ORIGIN);
                } catch (Throwable ignored) {
                }
                b.append(",\"full_collision\":").append(full);
                int color = 0;
                try {
                    color = s.getMapColor(EmptyBlockGetter.INSTANCE, ORIGIN).col;
                } catch (Throwable ignored) {
                }
                b.append(",\"map_color\":").append(color);

                // The shape the crosshair aims at. A block whose shape itself moves with its random offset (it differs from one
                // position to another) is written without the offset, and "outline_offset" says so.
                final List<double[]> boxes = new ArrayList<>();
                final List<double[]> edges = new ArrayList<>();
                boolean outlineMoves = false;
                try {
                    VoxelShape shape = s.getShape(EmptyBlockGetter.INSTANCE, ORIGIN);
                    if (s.hasOffsetFunction()) {
                        for (BlockPos other : OTHER_PLACES) {
                            final Vec3 o = s.getOffset(other);
                            final Vec3 here = s.getOffset(ORIGIN);
                            if (o.equals(here)) continue;
                            if (!boxesOf(s.getShape(EmptyBlockGetter.INSTANCE, other)).equals(boxesOf(shape))) outlineMoves = true;
                            break;
                        }
                    }
                    final boolean moved = outlineMoves;
                    if (moved) {
                        final Vec3 o = s.getOffset(ORIGIN);
                        shape = shape.move(-o.x, -o.y, -o.z);
                    }
                    shape.forAllBoxes((x0, y0, z0, x1, y1, z1) -> boxes.add(moved ? new double[] {tidy(x0), tidy(y0), tidy(z0), tidy(x1), tidy(y1), tidy(z1)} : new double[] {x0, y0, z0, x1, y1, z1}));
                    shape.forAllEdges((x0, y0, z0, x1, y1, z1) -> edges.add(moved ? new double[] {tidy(x0), tidy(y0), tidy(z0), tidy(x1), tidy(y1), tidy(z1)} : new double[] {x0, y0, z0, x1, y1, z1}));
                } catch (Throwable ignored) {
                    boxes.clear();
                    edges.clear();
                }
                b.append(",\"outline_offset\":").append(outlineMoves);
                b.append(",\"outline\":");
                appendBoxes(b, boxes);
                b.append(",\"outline_edges\":");
                appendBoxes(b, edges);

                b.append(",\"friction\":").append(num(block.getFriction()));
                b.append(",\"speed_factor\":").append(num(block.getSpeedFactor()));
                b.append(",\"jump_factor\":").append(num(block.getJumpFactor()));
                b.append(",\"explosion_resistance\":").append(num(block.getExplosionResistance()));
                b.append(",\"item\":").append(quote(itemId(block.asItem())));
                b.append(",\"sound\":").append(soundJson(soundsOf(s)));
                b.append('}');
                w.write(b.toString());
            }
            w.write("]}");
        }
    }

    private static final BlockPos[] OTHER_PLACES = {new BlockPos(1, 0, 0), new BlockPos(3, 0, 5), new BlockPos(7, 2, 11), new BlockPos(-5, 9, 2)};

    private static List<String> boxesOf(VoxelShape shape) {
        final List<String> out = new ArrayList<>();
        shape.forAllBoxes((x0, y0, z0, x1, y1, z1) -> out.add(tidy(x0) + " " + tidy(y0) + " " + tidy(z0) + " " + tidy(x1) + " " + tidy(y1) + " " + tidy(z1)));
        return out;
    }

    private static String soundJson(BlockSoundSet s) {
        final StringBuilder b = new StringBuilder();
        b.append("{\"volume\":").append(num(s.volume())).append(",\"pitch\":").append(num(s.pitch()));
        final String[] names = {"break", "step", "place", "hit", "fall"};
        final List<Optional<Holder<SoundEvent>>> events = List.of(s.breakSound(), s.stepSound(), s.placeSound(), s.hitSound(), s.fallSound());
        for (int i = 0; i < names.length; ++i) {
            final String id = soundId(events.get(i));
            if (id != null) b.append(",\"").append(names[i]).append("\":{\"id\":").append(quote(id)).append('}');
        }
        return b.append('}').toString();
    }

    private static void appendBoxes(StringBuilder b, List<double[]> boxes) {
        b.append('[');
        for (int i = 0; i < boxes.size(); ++i) {
            if (i != 0) b.append(',');
            b.append('[');
            final double[] v = boxes.get(i);
            for (int k = 0; k < v.length; ++k) b.append(k == 0 ? "" : ",").append(num(v[k]));
            b.append(']');
        }
        b.append(']');
    }

    // ------------------------------------------------------------------------------------------------------------
    // block-behaviours.json: {"blocks":[{"name":"minecraft:sand","class":["ColoredFallingBlock","FallingBlock","Block"],"interfaces":[...],
    // "fields":{...},"dynamic_shape":false,"item":"minecraft:sand"},...]}: what each block's class is and the values it was made with.
    // ("name" first and no spaces: the client also scans this file as text.)

    private static String simpleName(Class<?> c) {
        final String n = c.getName();
        return n.substring(n.lastIndexOf('.') + 1).replace('$', '.');
    }

    private static String fieldValue(Object v, int depth) {
        if (v == null) return "null";
        if (v instanceof Boolean) return v.toString();
        if (v instanceof Integer || v instanceof Long || v instanceof Short || v instanceof Byte) return v.toString();
        if (v instanceof Float f) return num(f);
        if (v instanceof Double d) return num(d);
        if (v instanceof String s) return quote(s);
        if (v instanceof Enum<?> e) return quote(e.name());
        if (v instanceof Block b) return quote(blockId(b));
        if (v instanceof Item i) return quote(itemId(i));
        if (v instanceof Fluid f) return quote(BuiltInRegistries.FLUID.getKey(f).toString());
        if (v instanceof BlockState s) return "{\"state\":" + stateId(s) + "}";
        if (v instanceof ResourceKey<?> k) return quote(k.identifier().toString());
        if (v instanceof Holder<?> h) {
            final Optional<? extends ResourceKey<?>> key = h.unwrapKey();
            if (key.isPresent()) return quote(key.get().identifier().toString());
        }
        if (v instanceof net.minecraft.tags.TagKey<?> t) return quote("#" + t.location());
        if (v instanceof Map<?, ?> m && depth < 2 && !m.isEmpty() && m.keySet().iterator().next() instanceof Block) {
            final TreeMap<String, String> sorted = new TreeMap<>();
            for (Map.Entry<?, ?> e : m.entrySet()) {
                if (e.getKey() instanceof Block b) sorted.put(blockId(b), fieldValue(e.getValue(), depth + 1));
            }
            final StringBuilder b = new StringBuilder("{");
            boolean first = true;
            for (Map.Entry<String, String> e : sorted.entrySet()) {
                b.append(first ? "" : ",").append(quote(e.getKey())).append(':').append(e.getValue());
                first = false;
            }
            return b.append('}').toString();
        }
        return quote("<" + simpleName(v.getClass()) + ">");
    }

    private static String fieldsOf(Block block) {
        final StringBuilder b = new StringBuilder("{");
        boolean first = true;
        final List<Class<?>> chain = new ArrayList<>();
        for (Class<?> c = block.getClass(); c != null && c != Block.class && c != BlockBehaviour.class; c = c.getSuperclass()) chain.add(0, c);
        final Set<String> seen = new LinkedHashSet<>();
        for (Class<?> c : chain) {
            for (Field f : c.getDeclaredFields()) {
                if (Modifier.isStatic(f.getModifiers()) || f.isSynthetic() || !seen.add(f.getName())) continue;
                String value;
                try {
                    f.setAccessible(true);
                    value = fieldValue(f.get(block), 0);
                } catch (Throwable t) {
                    continue;
                }
                b.append(first ? "" : ",").append(quote(f.getName())).append(':').append(value);
                first = false;
            }
        }
        return b.append('}').toString();
    }

    private static void blockBehaviours(Path path) throws IOException {
        try (BufferedWriter w = writer(path)) {
            w.write("{\"blocks\":[");
            boolean firstBlock = true;
            for (Block block : BuiltInRegistries.BLOCK) {
                final StringBuilder b = new StringBuilder();
                if (!firstBlock) b.append(',');
                firstBlock = false;
                b.append("{\"name\":").append(quote(blockId(block))).append(",\"class\":[");
                final Set<String> interfaces = new LinkedHashSet<>();
                boolean first = true;
                for (Class<?> c = block.getClass(); c != null && c != Object.class; c = c.getSuperclass()) {
                    if (c != BlockBehaviour.class) {
                        b.append(first ? "" : ",").append(quote(simpleName(c)));
                        first = false;
                    }
                    collectInterfaces(c, interfaces);
                }
                b.append("],\"interfaces\":[");
                first = true;
                for (String name : interfaces) {
                    b.append(first ? "" : ",").append(quote(name));
                    first = false;
                }
                b.append("],\"fields\":").append(fieldsOf(block));
                b.append(",\"dynamic_shape\":").append(block.hasDynamicShape());
                b.append(",\"item\":").append(quote(itemId(block.asItem()))).append('}');
                w.write(b.toString());
            }
            w.write("]}");
        }
    }

    private static void collectInterfaces(Class<?> c, Set<String> into) {
        for (Class<?> i : c.getInterfaces()) {
            into.add(simpleName(i));  // (the ones the class itself names, not what those extend)
        }
    }

    // ------------------------------------------------------------------------------------------------------------
    // cached-collision.nbt: {"shapes":[{"x":long[] (the bits of the doubles),"y","z","occupied":byte[] in (x*ny+y)*nz+z order}, ...],
    // "cached_shapes": int[] (a shape index for every state, -1 where the shape depends on the world), "states", "DataVersion"}

    private static final Field DISCRETE_SHAPE;
    static {
        try {
            DISCRETE_SHAPE = VoxelShape.class.getDeclaredField("shape");
            DISCRETE_SHAPE.setAccessible(true);
        } catch (ReflectiveOperationException e) {
            throw new ExceptionInInitializerError(e);
        }
    }

    private static long[] bitsOf(DoubleList list) {
        final long[] out = new long[list.size()];
        for (int i = 0; i < out.length; ++i) out[i] = Double.doubleToRawLongBits(list.getDouble(i) + 0.0);  // (+0.0: no negative zero)
        return out;
    }

    private static void cachedCollision(Path path) throws Exception {
        final ListTag shapes = new ListTag();
        final Map<String, Integer> index = new HashMap<>();
        final int n = Block.BLOCK_STATE_REGISTRY.size();
        final int[] cached = new int[n];
        final ListTag states = new ListTag();
        int dynamic = 0;
        for (int i = 0; i < n; ++i) {
            final BlockState s = Block.BLOCK_STATE_REGISTRY.byId(i);
            states.add(NbtUtils.writeBlockState(s));
            VoxelShape shape = null;
            if (!s.getBlock().hasDynamicShape()) {
                try {
                    shape = s.getCollisionShape(EmptyBlockGetter.INSTANCE, ORIGIN);
                } catch (Throwable ignored) {
                }
            }
            if (shape == null) {
                cached[i] = -1;
                ++dynamic;
                continue;
            }
            long[] x, y, z;
            byte[] occupied;
            if (shape.isEmpty()) {
                x = y = z = new long[] {Double.doubleToRawLongBits(0.0)};
                occupied = new byte[0];
            } else {
                x = bitsOf(shape.getCoords(Direction.Axis.X));
                y = bitsOf(shape.getCoords(Direction.Axis.Y));
                z = bitsOf(shape.getCoords(Direction.Axis.Z));
                final DiscreteVoxelShape d = (DiscreteVoxelShape) DISCRETE_SHAPE.get(shape);
                final int nx = x.length - 1, ny = y.length - 1, nz = z.length - 1;
                if (d.getXSize() != nx || d.getYSize() != ny || d.getZSize() != nz) throw new IllegalStateException("the grid of " + s + " does not match its coordinates");
                occupied = new byte[nx * ny * nz];
                for (int ix = 0; ix < nx; ++ix) {
                    for (int iy = 0; iy < ny; ++iy) {
                        for (int iz = 0; iz < nz; ++iz) occupied[(ix * ny + iy) * nz + iz] = (byte) (d.isFull(ix, iy, iz) ? 1 : 0);
                    }
                }
            }
            final String key = java.util.Arrays.toString(x) + java.util.Arrays.toString(y) + java.util.Arrays.toString(z) + java.util.Arrays.toString(occupied);
            Integer at = index.get(key);
            if (at == null) {
                at = shapes.size();
                index.put(key, at);
                final CompoundTag tag = new CompoundTag();
                tag.put("x", new LongArrayTag(x));
                tag.put("y", new LongArrayTag(y));
                tag.put("z", new LongArrayTag(z));
                tag.put("occupied", new ByteArrayTag(occupied));
                shapes.add(tag);
            }
            cached[i] = at;
        }
        final CompoundTag root = new CompoundTag();
        root.put("cached_shapes", new IntArrayTag(cached));
        root.put("shapes", shapes);
        root.putInt("DataVersion", SharedConstants.getCurrentVersion().dataVersion().version());
        root.put("states", states);
        NbtIo.write(root, path);
        System.out.println("  " + shapes.size() + " shapes for " + n + " states (" + dynamic + " depend on the world)");
    }

    // ------------------------------------------------------------------------------------------------------------
    // movement-properties.nbt: {"blocks":{"minecraft:slime_block":{"bounceRestitution":1f,"fallDistanceReduction":0f,"friction","speedFactor","jumpFactor","fenceGate"},...}}

    private static float floatField(Block block, String name) {
        try {
            final Field f = BlockBehaviour.class.getDeclaredField(name);
            f.setAccessible(true);
            return f.getFloat(block);
        } catch (ReflectiveOperationException e) {
            return 0.0f;
        }
    }

    private static void movementProperties(Path path) throws IOException {
        final CompoundTag blocks = new CompoundTag();
        for (Block block : BuiltInRegistries.BLOCK) {
            final CompoundTag t = new CompoundTag();
            t.putBoolean("fenceGate", block instanceof FenceGateBlock);
            t.putFloat("bounceRestitution", floatField(block, "bounceRestitution"));
            t.putFloat("fallDistanceReduction", floatField(block, "fallDistanceReduction"));
            t.putFloat("speedFactor", block.getSpeedFactor());
            t.putFloat("friction", block.getFriction());
            t.putFloat("jumpFactor", block.getJumpFactor());
            blocks.put(blockId(block), t);
        }
        final CompoundTag root = new CompoundTag();
        root.put("blocks", blocks);
        root.putInt("DataVersion", SharedConstants.getCurrentVersion().dataVersion().version());
        NbtIo.write(root, path);
    }

    // ------------------------------------------------------------------------------------------------------------
    // creative-inventory.json: the creative tabs with their stacks as the game writes a stack (SNBT); the search tab also has the
    // tooltip lines and the item tags of every stack.

    private static String stackText(ItemStack stack) {
        return ItemStack.CODEC.encodeStart(registries.createSerializationContext(NbtOps.INSTANCE), stack).getOrThrow().toString();
    }

    private static List<String> stackTexts(Collection<ItemStack> stacks) {
        final List<String> out = new ArrayList<>();
        for (ItemStack s : stacks) out.add(stackText(s));
        return out;
    }

    private static String stringArray(Collection<String> values) {
        final StringBuilder b = new StringBuilder("[");
        boolean first = true;
        for (String v : values) {
            b.append(first ? "" : ",").append(quote(v));
            first = false;
        }
        return b.append(']').toString();
    }

    private static void creativeInventory(Path path) throws IOException {
        // Without operator items first (what a tab shows to everyone), then with them.
        CreativeModeTabs.tryRebuildTabContents(FeatureFlags.DEFAULT_FLAGS, false, registries);
        final Map<CreativeModeTab, Set<String>> plain = new HashMap<>();
        final Map<CreativeModeTab, Boolean> visible = new HashMap<>();
        final Set<String> plainSearch = new LinkedHashSet<>(stackTexts(CreativeModeTabs.searchTab().getSearchTabDisplayItems()));
        for (CreativeModeTab tab : BuiltInRegistries.CREATIVE_MODE_TAB) {
            plain.put(tab, new LinkedHashSet<>(stackTexts(tab.getDisplayItems())));
            visible.put(tab, tab.shouldDisplay());
        }
        CreativeModeTabs.tryRebuildTabContents(FeatureFlags.DEFAULT_FLAGS, true, registries);
        final Item.TooltipContext tooltips = Item.TooltipContext.of(registries);
        try (BufferedWriter w = writer(path)) {
            w.write("{\"schema\":3,\"tabs\":[");
            boolean firstTab = true;
            for (CreativeModeTab tab : BuiltInRegistries.CREATIVE_MODE_TAB) {
                final boolean search = tab.getType() == CreativeModeTab.Type.SEARCH;
                final Collection<ItemStack> stacks = search ? tab.getSearchTabDisplayItems() : tab.getDisplayItems();
                final List<String> texts = stackTexts(stacks);
                final StringBuilder b = new StringBuilder();
                if (!firstTab) b.append(',');
                firstTab = false;
                b.append("{\"id\":").append(quote(BuiltInRegistries.CREATIVE_MODE_TAB.getKey(tab).toString()));
                b.append(",\"type\":").append(quote(tab.getType().name()));
                b.append(",\"row\":").append(quote(tab.row().name()));
                b.append(",\"column\":").append(tab.column());
                b.append(",\"title\":").append(quote(tab.getDisplayName().getString()));
                b.append(",\"icon\":").append(quote(stackText(tab.getIconItem())));
                b.append(",\"visible\":").append(visible.get(tab));
                b.append(",\"items\":").append(stringArray(texts));
                final List<String> operator = new ArrayList<>();
                final Set<String> everyone = search ? plainSearch : plain.get(tab);
                for (String t : texts) {
                    if (!everyone.contains(t)) operator.add(t);
                }
                if (!operator.isEmpty()) b.append(",\"permissions_only\":").append(stringArray(operator));
                if (search) {
                    b.append(",\"lines\":[");
                    boolean first = true;
                    for (ItemStack s : stacks) {
                        final List<String> lines = new ArrayList<>();
                        try {
                            for (net.minecraft.network.chat.Component c : s.getTooltipLines(tooltips, null, TooltipFlag.NORMAL.asCreative())) {
                                final String line = c.getString();
                                if (!line.isBlank()) lines.add(line.strip());
                            }
                        } catch (Throwable t) {
                            lines.clear();
                        }
                        if (lines.isEmpty()) lines.add(s.getHoverName().getString());
                        b.append(first ? "" : ",").append(stringArray(lines));
                        first = false;
                    }
                    b.append("],\"tags\":[");
                    first = true;
                    for (ItemStack s : stacks) {
                        final List<String> tags = new ArrayList<>();
                        try (Stream<net.minecraft.tags.TagKey<Item>> stream = s.typeHolder().tags()) {
                            stream.forEach(t -> tags.add(t.location().toString()));
                        }
                        b.append(first ? "" : ",").append(stringArray(tags));
                        first = false;
                    }
                    b.append(']');
                }
                b.append('}');
                w.write(b.toString());
            }
            w.write("]}");
        }
    }

    // ------------------------------------------------------------------------------------------------------------
    // entity-models.json: {"minecraft:pig#main":{"pose":[x,y,z,xRot,yRot,zRot,xScale,yScale,zScale],"polygons":[[[x,y,z,u,v] x4],...],
    // "normals":[[x,y,z],...],"children":{"head":{...}}},...} (no spaces: the client looks a model up as text)

    private static final Field PART_CUBES, PART_CHILDREN;
    static {
        try {
            PART_CUBES = ModelPart.class.getDeclaredField("cubes");
            PART_CUBES.setAccessible(true);
            PART_CHILDREN = ModelPart.class.getDeclaredField("children");
            PART_CHILDREN.setAccessible(true);
        } catch (ReflectiveOperationException e) {
            throw new ExceptionInInitializerError(e);
        }
    }

    @SuppressWarnings("unchecked")
    private static void writePart(Writer w, ModelPart part) throws Exception {
        final PartPose p = part.getInitialPose();
        w.write("{\"pose\":[" + num(p.x()) + "," + num(p.y()) + "," + num(p.z()) + "," + num(p.xRot()) + "," + num(p.yRot()) + "," + num(p.zRot()) + "," + num(p.xScale()) + "," +
                num(p.yScale()) + "," + num(p.zScale()) + "],\"polygons\":[");
        final StringBuilder normals = new StringBuilder();
        boolean first = true;
        for (ModelPart.Cube cube : (List<ModelPart.Cube>) PART_CUBES.get(part)) {
            for (ModelPart.Polygon polygon : cube.polygons) {
                final StringBuilder b = new StringBuilder(first ? "[" : ",[");
                final ModelPart.Vertex[] vs = polygon.vertices();
                for (int i = 0; i < vs.length; ++i) {
                    final ModelPart.Vertex v = vs[i];
                    b.append(i == 0 ? "[" : ",[").append(num(v.x())).append(',').append(num(v.y())).append(',').append(num(v.z())).append(',').append(num(v.u())).append(',').append(num(v.v())).append(']');
                }
                w.write(b.append(']').toString());
                normals.append(first ? "[" : ",[").append(num(polygon.normal().x())).append(',').append(num(polygon.normal().y())).append(',').append(num(polygon.normal().z())).append(']');
                first = false;
            }
        }
        w.write("],\"normals\":[" + normals + "],\"children\":{");
        first = true;
        for (Map.Entry<String, ModelPart> child : ((Map<String, ModelPart>) PART_CHILDREN.get(part)).entrySet()) {
            w.write((first ? "" : ",") + quote(child.getKey()) + ":");
            writePart(w, child.getValue());
            first = false;
        }
        w.write("}}");
    }

    private static void entityModels(Path path) throws Exception {
        final Map<ModelLayerLocation, LayerDefinition> roots = LayerDefinitions.createRoots();
        try (BufferedWriter w = writer(path)) {
            w.write('{');
            boolean first = true;
            for (Map.Entry<ModelLayerLocation, LayerDefinition> e : roots.entrySet()) {
                w.write((first ? "" : ",") + quote(e.getKey().model() + "#" + e.getKey().layer()) + ":");
                writePart(w, e.getValue().bakeRoot());
                first = false;
            }
            w.write('}');
        }
        System.out.println("  " + roots.size() + " models");
    }

    // ------------------------------------------------------------------------------------------------------------
    // items.json: {"minecraft:apple":{<its components>},...}, from the data generator's one file per item.

    private static void items(Path componentsDir, Path path) throws IOException {
        final TreeMap<String, JsonElement> all = new TreeMap<>();
        try (Stream<Path> files = Files.list(componentsDir)) {
            for (Path file : (Iterable<Path>) files::iterator) {
                final String name = file.getFileName().toString();
                if (!name.endsWith(".json")) continue;
                final JsonObject doc = JsonParser.parseString(Files.readString(file, StandardCharsets.UTF_8)).getAsJsonObject();
                all.put("minecraft:" + name.substring(0, name.length() - 5), doc.has("components") ? doc.get("components") : doc);
            }
        }
        final JsonObject root = new JsonObject();
        for (Map.Entry<String, JsonElement> e : all.entrySet()) root.add(e.getKey(), e.getValue());
        Files.writeString(path, root.toString(), StandardCharsets.UTF_8);
        System.out.println("  " + all.size() + " items");
    }

    private FalconExport() {}
}
