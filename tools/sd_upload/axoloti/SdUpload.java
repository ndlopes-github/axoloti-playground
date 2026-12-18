package axoloti;

// Headless "Upload to SD Card" (and "as Startup"): the patcher's own
// Patch.UploadToSDCard, after the same start-up as its -runTest mode.
// Args: patch files; a "start:" prefix also uploads that patch as /start.bin.
// -Dsdup.keep=<dir>: where copies of the uploaded binaries are kept.
import axoloti.object.AxoObjects;
import axoloti.sd.SDCardInfo;
import axoloti.sd.SDFileInfo;
import axoloti.utils.Preferences;
import java.io.File;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import org.simpleframework.xml.convert.AnnotationStrategy;
import org.simpleframework.xml.core.Persister;
import org.simpleframework.xml.stream.Format;
import qcmds.CommandManager;
import qcmds.SCmdGetFileList;

public class SdUpload {
    public static void main(String[] args) throws Exception {
        Method ip = Axoloti.class.getDeclaredMethod("initProperties");
        ip.setAccessible(true);
        ip.invoke(null);
        Preferences.LoadPreferences();
        Preferences.getInstance().applyTheme();
        Synonyms.instance();
        MainFrame frame = new MainFrame(new String[] {"-sdUpload"});
        frame.setVisible(false);
        AxoObjects objs = new AxoObjects();
        objs.LoadAxoObjects();
        System.out.println("Waiting for libraries to load...");
        Thread.sleep(10000);
        frame.SetGrabFocusOnSevereErrors(false);
        for (int i = 0; i < 60 && !USBBulkConnection.getInstance().isConnected(); i++) Thread.sleep(500);
        if (!USBBulkConnection.getInstance().isConnected()) {
            System.out.println("=== SDUPLOAD no connection to the Core");
            System.exit(2);
        }
        final File keep = new File(System.getProperty("sdup.keep"));
        ArrayList<String[]> expect = new ArrayList<>();  // {sd path, local copy}
        for (String a : args) {
            final boolean startup = a.startsWith("start:");
            final File f = new File(startup ? a.substring(6) : a);
            Persister serializer = new Persister(new AnnotationStrategy(), new Format(2));
            PatchGUI patch = serializer.read(PatchGUI.class, f);
            PatchFrame pf = new PatchFrame(patch);
            pf.createBufferStrategy(1);
            patch.setFileNamePath(f.getPath());
            patch.PostContructor();
            final String name = patch.getSDCardPath();
            final String sd = "/" + name + "/patch.bin";
            System.out.println("=== SDUPLOAD " + f.getName() + " -> " + sd);
            patch.UploadToSDCard(sd);
            if (startup) {
                System.out.println("=== SDUPLOAD " + f.getName() + " -> /start.bin");
                patch.UploadToSDCard("/start.bin");
            }
            final File kb = new File(keep, name + ".bin");
            final File ks = new File(keep, name + ".bin_sram3");
            Files.copy(patch.getBinFile().toPath(), kb.toPath(), StandardCopyOption.REPLACE_EXISTING);
            expect.add(new String[] {sd, kb.getPath()});
            if (startup) expect.add(new String[] {"/start.bin", kb.getPath()});
            if (patch.getBinFile_sram3().exists() && patch.getBinFile_sram3().length() > 0) {
                Files.copy(patch.getBinFile_sram3().toPath(), ks.toPath(), StandardCopyOption.REPLACE_EXISTING);
                expect.add(new String[] {sd + "_sram3", ks.getPath()});
                if (startup) expect.add(new String[] {"/start.bin_sram3", ks.getPath()});
            }
        }
        // read the card's list back and compare sizes
        SDCardInfo.getInstance().clear();
        CommandManager.getInstance().startLongOperation();
        SCmdGetFileList ls = new SCmdGetFileList();
        ls.Do();
        CommandManager.getInstance().endLongOperation();
        ls.waitForCompletion();
        int bad = 0;
        for (String[] e : expect) {
            SDFileInfo fi = SDCardInfo.getInstance().find(e[0]);
            long local = new File(e[1]).length();
            boolean ok = fi != null && fi.getSize() == local;
            if (!ok) bad++;
            System.out.println("=== SDCHECK " + e[0] + " card " + (fi == null ? "missing" : fi.getSize())
                    + " local " + local + (ok ? " ok" : " MISMATCH"));
        }
        System.out.println("=== SDUPLOAD done, " + bad + " mismatches");
        System.exit(bad == 0 ? 0 : 1);
    }
}
