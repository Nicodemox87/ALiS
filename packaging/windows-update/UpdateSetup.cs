// SPDX-License-Identifier: GPL-2.0-or-later
// Offline update wizard. Built with the Windows .NET Framework compiler.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("ALiS Windows Update Setup")]
[assembly: AssemblyProduct("ALiS - Archaeological LiDAR Studio")]
[assembly: AssemblyCompany("Nicodemo Abate - CNR-ISPC")]
[assembly: AssemblyVersion("0.1.521.3")]
[assembly: AssemblyFileVersion("0.1.521.3")]
[assembly: AssemblyInformationalVersion("0.1.0-alpha.5.21-update-r3")]

namespace ALiSUpdate {
    public class PayloadRecord { public string path {get;set;} public long bytes {get;set;} public string sha256 {get;set;} }
    public class InstallRecord { public string Relative; public string Target; public byte[] Bytes; public string Hash; public string PreviousHash; public bool Existed; }
    public class Receipt {
        public string version {get;set;} public string packaging_revision {get;set;} public string installed_utc {get;set;}
        public string host {get;set;} public string backup {get;set;} public string dll_sha256 {get;set;} public int payload_files {get;set;}
    }
    public class Report {
        public bool success {get;set;} public string operation {get;set;} public string version {get;set;} public string target {get;set;}
        public string backup {get;set;} public string error {get;set;} public bool rollback_complete {get;set;}
        public int changed_files {get;set;} public int verified_files {get;set;}
    }
    public sealed class Engine : IDisposable {
        public const string Version="0.1.0-alpha.5.21";
        public const string Revision="update-r3";
        public const string ZipHash="7da8c6af2fc4b365226e421b46f27020e926f3886ec491475b7f8498a24cbe4d";
        public const string DllHash="d58b60bc15887e30f8d905f16d15234b22c68093341e7190944e50d5e8e218f9";
        public readonly string LogPath;
        public Action<string> Progress;
        StreamWriter log;
        readonly JavaScriptSerializer json=new JavaScriptSerializer {MaxJsonLength=8*1024*1024};
        public Engine(string logPath) {
            LogPath=Path.GetFullPath(logPath);Directory.CreateDirectory(Path.GetDirectoryName(LogPath));
            log=new StreamWriter(new FileStream(LogPath,FileMode.CreateNew,FileAccess.Write,FileShare.Read),new UTF8Encoding(false));log.AutoFlush=true;
            Say("ALiS "+Version+" "+Revision+" / "+DateTime.UtcNow.ToString("o"));
        }
        public void Say(string message) {log.WriteLine(DateTime.UtcNow.ToString("o")+" "+message);if(Progress!=null)Progress(message);}
        public static string Hash(byte[] value) {using(var h=SHA256.Create())return BitConverter.ToString(h.ComputeHash(value)).Replace("-","").ToLowerInvariant();}
        public static string FileHash(string file) {using(var h=SHA256.Create())using(var s=File.OpenRead(file))return BitConverter.ToString(h.ComputeHash(s)).Replace("-","").ToLowerInvariant();}
        static string Root(string root) {
            string full=Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar,Path.AltDirectorySeparatorChar);
            if(full.Length<4||String.Equals(full,Path.GetPathRoot(full).TrimEnd('\\'),StringComparison.OrdinalIgnoreCase))throw new IOException("Selezionare la cartella di CloudCompare, non la radice del disco.");
            return full;
        }
        static string TargetPath(string root,string relative) {
            if(String.IsNullOrWhiteSpace(relative)||Path.IsPathRooted(relative)||relative.Contains(":"))throw new IOException("Percorso del pacchetto non sicuro.");
            var segments=relative.Replace('\\','/').Split('/');
            if(segments.Any(x=>x==".."||x=="."||x.Length==0))throw new IOException("Percorso relativo non sicuro: "+relative);
            string full=Path.GetFullPath(Path.Combine(root,Path.Combine(segments)));
            if(!full.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new IOException("Percorso esterno alla cartella scelta.");
            string at=root;CheckLink(at);
            foreach(string part in segments) {at=Path.Combine(at,part);CheckLink(at);}
            return full;
        }
        static void CheckLink(string path) {
            if((File.Exists(path)||Directory.Exists(path))&&(File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)throw new IOException("Il percorso contiene un collegamento/junction: "+path+". Selezionare una cartella reale.");
        }
        static void CheckPE64(string path) {
            using(var s=File.OpenRead(path))using(var r=new BinaryReader(s)) {
                if(s.Length<64||r.ReadUInt16()!=0x5a4d)throw new IOException("Eseguibile Windows non valido: "+path);
                s.Position=60;int offset=r.ReadInt32();if(offset<64||offset>s.Length-6)throw new IOException("Header PE non valido.");
                s.Position=offset;if(r.ReadUInt32()!=0x4550||r.ReadUInt16()!=0x8664)throw new IOException("Serve CloudCompare x64 (non x86 o ARM64).");
            }
        }
        public static string CheckHost(string target,Action<string> diagnostic=null) {
            string root=Root(target);CheckLink(root);
            string exe=TargetPath(root,"CloudCompare.exe"),qt=TargetPath(root,"Qt5Core.dll");
            if(!File.Exists(exe)||!File.Exists(qt))throw new IOException("Selezionare la cartella che contiene CloudCompare.exe e Qt5Core.dll. Serve CloudCompare 2.13.2 x64 / Qt5; non Qt6.");
            CheckPE64(exe);CheckPE64(qt);
            // Some official portable installs omit CHANGELOG.md, or prepend a
            // longer Markdown introduction. Never infer Qt6 merely from that.
            string exeHash=FileHash(exe),qtHash=FileHash(qt);
            bool knownHost=exeHash=="6f79a0e283b06c48e618df145c0a26d0da39c798b19d08c3e934c07e6212172c";
            bool knownQt=qtHash=="8d2ff4ce9096ddccc4f4cd62c2e41fc854cfd1b0d6e8d296645a7f5fd4ae565a";
            string product=FileVersionInfo.GetVersionInfo(exe).ProductVersion??"";
            string qtVersion=FileVersionInfo.GetVersionInfo(qt).ProductVersion??"";
            string changes=TargetPath(root,"CHANGELOG.md"),firstRelease=null;
            var heading=new System.Text.RegularExpressions.Regex(@"^\s*(?:#{1,6}\s*)?v?(\d+\.\d+(?:\.\d+)?)(?:\s|$|\()");
            if(File.Exists(changes))foreach(string line in File.ReadLines(changes).Take(256)) {
                var match=heading.Match(line);if(match.Success){firstRelease=line.Trim();break;}
            }
            if(diagnostic!=null)diagnostic("Host SHA256="+exeHash+"; Qt5Core SHA256="+qtHash+"; ProductVersion="+product+"; Qt="+qtVersion+"; first CHANGELOG release="+(firstRelease??"absent"));
            if(firstRelease!=null) {
                var match=heading.Match(firstRelease);
                if(match.Groups[1].Value!="2.13.2"||System.Text.RegularExpressions.Regex.IsMatch(firstRelease,@"(?i)alpha|beta|dev|\brc\b"))throw new IOException("Versione dichiarata dal CHANGELOG: "+firstRelease+". Serve CloudCompare 2.13.2 stabile x64 / Qt5. Non e stata modificata l'installazione.");
            }
            bool versioned=System.Text.RegularExpressions.Regex.IsMatch(product,@"^2\.13\.2(?:\.0)?(?:\s*\(Kharkiv[^)]*\))?$");
            if(!String.IsNullOrEmpty(product)&&!versioned)throw new IOException("ProductVersion rilevata: "+product+". Questo pacchetto richiede CloudCompare 2.13.2 stabile.");
            if(!(knownHost||versioned))throw new IOException("Versione di CloudCompare non verificabile: build non identificata tramite SHA256 o ProductVersion. Il solo CHANGELOG non prova la versione del programma. Non significa che sia Qt6. Aprire Help > About e inviare questo log; nessun file e stato modificato.");
            if(!knownQt&&!System.Text.RegularExpressions.Regex.IsMatch(qtVersion,@"^5\.15\.2(?:\.0)?$"))throw new IOException("Runtime Qt non compatibile o non identificato: "+qtVersion+". Serve Qt 5.15.2 x64 della distribuzione CloudCompare 2.13.2.");
            string receipt=TargetPath(root,"doc/ALiS/INSTALL_RECEIPT.json");
            if(File.Exists(receipt)) {
                var old=new JavaScriptSerializer().Deserialize<Receipt>(File.ReadAllText(receipt));
                if(old!=null&&!String.IsNullOrEmpty(old.version)&&CompareVersions(old.version,Version)>0)throw new IOException("La cartella contiene ALiS "+old.version+", piu recente di "+Version+". Downgrade rifiutato.");
            }
            return root;
        }
        static int CompareVersions(string a,string b) {
            var rx=new System.Text.RegularExpressions.Regex(@"\d+");var aa=rx.Matches(a).Cast<System.Text.RegularExpressions.Match>().Select(x=>Int32.Parse(x.Value)).ToArray();var bb=rx.Matches(b).Cast<System.Text.RegularExpressions.Match>().Select(x=>Int32.Parse(x.Value)).ToArray();
            for(int i=0;i<Math.Max(aa.Length,bb.Length);i++){int av=i<aa.Length?aa[i]:0,bv=i<bb.Length?bb[i]:0;if(av!=bv)return av.CompareTo(bv);}return 0;
        }
        public static bool ProtectedFolder(string target) {
            string full=Root(target);
            foreach(var special in new[]{Environment.SpecialFolder.ProgramFiles,Environment.SpecialFolder.ProgramFilesX86,Environment.SpecialFolder.Windows}) {
                string p=Environment.GetFolderPath(special);if(!String.IsNullOrEmpty(p)&&(full.Equals(p,StringComparison.OrdinalIgnoreCase)||full.StartsWith(p+"\\",StringComparison.OrdinalIgnoreCase)))return true;
            }return false;
        }
        public static bool Administrator {get {using(var identity=WindowsIdentity.GetCurrent())return new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator);}}
        static bool Allowed(string path) {return path=="plugins/ALIS_PLUGIN.dll"||path=="ALiS_prepare_block.exe"||path=="platforms/qminimal.dll"||path.StartsWith("worker/ALiS/",StringComparison.Ordinal)||path.StartsWith("doc/ALiS/",StringComparison.Ordinal);}
        public List<InstallRecord> ReadPayload(string root) {
            using(var source=Assembly.GetExecutingAssembly().GetManifestResourceStream("ALiSPayload")) {
                if(source==null)throw new IOException("Pacchetto incorporato assente.");
                byte[] bytes;using(var mem=new MemoryStream()){source.CopyTo(mem);bytes=mem.ToArray();}
                if(Hash(bytes)!=ZipHash)throw new IOException("Checksum del pacchetto incorporato non valido. Riscaricare l'installer ufficiale.");
                using(var mem=new MemoryStream(bytes))using(var zip=new ZipArchive(mem,ZipArchiveMode.Read)) {
                    var seen=new HashSet<string>(StringComparer.OrdinalIgnoreCase);var output=new List<InstallRecord>();
                    var entry=zip.GetEntry("PAYLOAD_SHA256.json");if(entry==null)throw new IOException("Manifest assente.");
                    PayloadRecord[] manifest;using(var reader=new StreamReader(entry.Open(),Encoding.UTF8))manifest=json.Deserialize<PayloadRecord[]>(reader.ReadToEnd());
                    if(manifest==null||manifest.Length<3||manifest.Length>1000)throw new IOException("Manifest non valido.");
                    foreach(var item in manifest) {
                        if(!Allowed(item.path)||!seen.Add(item.path))throw new IOException("File duplicato o non previsto: "+item.path);
                        string path=TargetPath(root,item.path);var content=zip.GetEntry("payload/"+item.path);
                        if(content==null||item.bytes<0||item.bytes>64*1024*1024||content.Length!=item.bytes)throw new IOException("Dimensione del payload non valida: "+item.path);
                        byte[] data;using(var stream=content.Open())using(var buffer=new MemoryStream()){stream.CopyTo(buffer);data=buffer.ToArray();}
                        if(Hash(data)!=item.sha256)throw new IOException("Checksum non valido: "+item.path);
                        if(item.path=="plugins/ALIS_PLUGIN.dll"&&item.sha256!=DllHash)throw new IOException("Il plugin non corrisponde alla build collaudata.");
                        output.Add(new InstallRecord {Relative=item.path,Target=path,Bytes=data,Hash=item.sha256});
                    }
                    foreach(string required in new[]{"plugins/ALIS_PLUGIN.dll","ALiS_prepare_block.exe","platforms/qminimal.dll"})if(!seen.Contains(required))throw new IOException("Componente obbligatorio assente: "+required);
                    return output;
                }
            }
        }
        public void Check(string target) {string root=CheckHost(target,Say);var files=ReadPayload(root);Say("Compatibilita e integrita verificate: "+files.Count+" file. Destinazione: "+root);}
        static void CheckHostClosed(string root) {
            foreach(var process in Process.GetProcessesByName("CloudCompare"))using(process) {
                string path;
                try {path=Path.GetFullPath(process.MainModule.FileName);}
                catch {throw new IOException("Impossibile verificare il percorso di un CloudCompare aperto. Salvare e chiuderlo prima dell'aggiornamento.");}
                if(path.Equals(Path.Combine(root,"CloudCompare.exe"),StringComparison.OrdinalIgnoreCase))throw new IOException("Il CloudCompare della destinazione e ancora aperto. Salvare e chiuderlo; nessun processo verra chiuso automaticamente.");
            }
        }
        static void AtomicWrite(string target,byte[] bytes) {
            Directory.CreateDirectory(Path.GetDirectoryName(target));string stage=target+".alis-new-"+Guid.NewGuid().ToString("N");
            try {File.WriteAllBytes(stage,bytes);if(FileHash(stage)!=Hash(bytes))throw new IOException("Verifica della copia temporanea fallita.");if(File.Exists(target))File.Replace(stage,target,null);else File.Move(stage,target);}
            finally {if(File.Exists(stage))File.Delete(stage);}
        }
        void SaveReport(Report report) {File.WriteAllText(LogPath+".json",json.Serialize(report),new UTF8Encoding(false));}
        public Report Install(string target) {
            var report=new Report {success=false,operation="install",version=Version,target=target,rollback_complete=true};
            var changed=new List<InstallRecord>();string root=null,backup=null;
            try {
                root=CheckHost(target,Say);CheckHostClosed(root);report.target=root;var files=ReadPayload(root);
                Say("Preflight superato. Nessun LAS/LAZ/BIN, modello o programma di terzi verra modificato.");
                string stamp=DateTime.UtcNow.ToString("yyyyMMdd-HHmmss")+"-"+Guid.NewGuid().ToString("N");
                backup=TargetPath(root,"ALiS-Backups/before-5.21-r3-"+stamp);Directory.CreateDirectory(backup);report.backup=backup;
                var receipt=new Receipt {version=Version,packaging_revision=Revision,installed_utc=DateTime.UtcNow.ToString("o"),host=root,backup=backup,dll_sha256=DllHash,payload_files=files.Count};
                byte[] receiptBytes=Encoding.UTF8.GetBytes(json.Serialize(receipt));
                files.Add(new InstallRecord {Relative="doc/ALiS/INSTALL_RECEIPT.json",Target=TargetPath(root,"doc/ALiS/INSTALL_RECEIPT.json"),Bytes=receiptBytes,Hash=Hash(receiptBytes)});
                // Finish and verify ALL backups before the first replacement.
                foreach(var file in files) {
                    file.Existed=File.Exists(file.Target);
                    if(file.Existed) {
                        file.PreviousHash=FileHash(file.Target);string saved=TargetPath(backup,file.Relative);Directory.CreateDirectory(Path.GetDirectoryName(saved));
                        File.Copy(file.Target,saved,false);if(FileHash(saved)!=file.PreviousHash)throw new IOException("Backup non verificato: "+file.Relative);
                    }
                }
                Say("Backup verificato: "+backup);
                foreach(var file in files) {
                    if(file.Existed&&file.PreviousHash==file.Hash){Say("Gia aggiornato: "+file.Relative);continue;}
                    // Account for possible failure after the atomic replacement.
                    changed.Add(file);AtomicWrite(file.Target,file.Bytes);
                    if(FileHash(file.Target)!=file.Hash)throw new IOException("Verifica installazione fallita: "+file.Relative);
                    Say("Aggiornato: "+file.Relative);
                }
                foreach(var file in files){if(FileHash(file.Target)!=file.Hash)throw new IOException("Verifica finale fallita: "+file.Relative);report.verified_files++;}
                report.changed_files=changed.Count;report.success=true;Say("ALiS "+Version+" installato e verificato. Backup e log conservati.");SaveReport(report);return report;
            } catch(Exception error) {
                report.error=error.Message;Say("ERRORE: "+error.Message);
                foreach(var file in changed.AsEnumerable().Reverse()) {
                    try {
                        if(file.Existed) {
                            string saved=TargetPath(backup,file.Relative);
                            if(FileHash(saved)!=file.PreviousHash)throw new IOException("Backup alterato: "+file.Relative);
                            // A locked target may never have been replaced: avoid a needless write.
                            if(!File.Exists(file.Target)||FileHash(file.Target)!=file.PreviousHash)AtomicWrite(file.Target,File.ReadAllBytes(saved));
                        } else if(File.Exists(file.Target))File.Delete(file.Target);
                    }catch(Exception rollback){report.rollback_complete=false;Say("RIPRISTINO DA VERIFICARE: "+file.Relative+": "+rollback.Message);}
                }
                report.changed_files=changed.Count;Say(report.rollback_complete?"Ripristino completato; file precedenti conservati.":"Ripristino incompleto: conservare il backup e il log, non riaprire il progetto prima della verifica.");
                SaveReport(report);return report;
            }
        }
        public static List<string> DetectHosts() {
            var found=new List<string>();
            Action<string> add=delegate(string p){if(String.IsNullOrWhiteSpace(p))return;try{p=Root(p.Trim('"'));if(File.Exists(Path.Combine(p,"CloudCompare.exe"))&&!found.Contains(p,StringComparer.OrdinalIgnoreCase))found.Add(p);}catch{}};
            foreach(var hive in new[]{RegistryHive.CurrentUser,RegistryHive.LocalMachine})foreach(var view in new[]{RegistryView.Registry64,RegistryView.Registry32}) {
                try {using(var key=RegistryKey.OpenBaseKey(hive,view))using(var uninstall=key.OpenSubKey(@"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall")) {
                    if(uninstall==null)continue;
                    foreach(var name in uninstall.GetSubKeyNames())using(var item=uninstall.OpenSubKey(name)) {
                        string label=Convert.ToString(item.GetValue("DisplayName"));if(label.IndexOf("ALiS",StringComparison.OrdinalIgnoreCase)<0&&label.IndexOf("CloudCompare",StringComparison.OrdinalIgnoreCase)<0)continue;
                        add(Convert.ToString(item.GetValue("InstallLocation")));add(Convert.ToString(item.GetValue("Inno Setup: App Path")));
                    }
                }}catch{}
            }
            add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"CloudCompare"));
            add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),@"Programs\CloudCompare"));
            add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),@"ALiS\CloudCompare"));
            return found;
        }
        public void Dispose(){if(log!=null){log.Dispose();log=null;}}
    }

    public sealed class Wizard : Form {
        readonly Engine engine; readonly ComboBox folder=new ComboBox();readonly TextBox messages=new TextBox();
        readonly Button install=new Button(),browse=new Button(),check=new Button();bool busy;
        public Wizard(Engine engine,string target,bool apply) {
            this.engine=engine;Text="ALiS 5.21 - Installazione / aggiornamento Windows";Size=new Size(780,610);MinimumSize=new Size(640,520);StartPosition=FormStartPosition.CenterScreen;Font=new Font("Segoe UI",10);
            using(var icon=Assembly.GetExecutingAssembly().GetManifestResourceStream("ALiSIcon"))if(icon!=null)Icon=new Icon(icon);
            var layout=new TableLayoutPanel {Dock=DockStyle.Fill,Padding=new Padding(20),ColumnCount=1,RowCount=7};Controls.Add(layout);
            layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            layout.Controls.Add(new Label {Text="ALiS - Archaeological LiDAR Studio",AutoSize=true,Font=new Font(Font.FontFamily,17,FontStyle.Bold),Margin=new Padding(0,0,0,12)});
            layout.Controls.Add(new Label {Text="Aggiorna il plugin alla 5.21 nella cartella esistente di CloudCompare.\nNessuna disinstallazione preventiva. Progetti, nuvole, modelli e runtime Python restano invariati.",AutoSize=true,MaximumSize=new Size(700,0),Margin=new Padding(0,0,0,12)});
            layout.Controls.Add(new Label {Text="Destinazione: cartella contenente CloudCompare.exe (2.13.2 x64 / Qt5)",AutoSize=true});
            var row=new TableLayoutPanel {Dock=DockStyle.Top,AutoSize=true,ColumnCount=2};row.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));row.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));folder.Dock=DockStyle.Fill;folder.DropDownStyle=ComboBoxStyle.DropDown;foreach(var p in Engine.DetectHosts())folder.Items.Add(p);if(target!=null)folder.Text=target;else if(folder.Items.Count>0)folder.SelectedIndex=0;
            browse.Text="Sfoglia...";browse.AutoSize=true;row.Controls.Add(folder,0,0);row.Controls.Add(browse,1,0);layout.Controls.Add(row);
            messages.Multiline=true;messages.ReadOnly=true;messages.ScrollBars=ScrollBars.Vertical;messages.Dock=DockStyle.Fill;messages.BackColor=SystemColors.Window;layout.Controls.Add(messages);
            var buttons=new FlowLayoutPanel {Dock=DockStyle.Top,AutoSize=true,WrapContents=true};check.Text="Verifica";check.AutoSize=true;install.Text="Installa / Aggiorna";install.AutoSize=true;var logs=new Button {Text="Apri log",AutoSize=true};buttons.Controls.Add(check);buttons.Controls.Add(install);buttons.Controls.Add(logs);layout.Controls.Add(buttons);
            layout.Controls.Add(new Label {Text="Richiede CloudCompare gia installato. Non installa l'host, Python o driver.\nFirma digitale non presente: verificare origine e SHA256; non disattivare le protezioni Windows.",AutoSize=true,MaximumSize=new Size(700,0),Margin=new Padding(0,10,0,0)});
            engine.Progress=delegate(string s){if(IsHandleCreated&&!IsDisposed)BeginInvoke(new Action(delegate{messages.AppendText(s+Environment.NewLine);}));};
            browse.Click+=delegate{using(var dialog=new FolderBrowserDialog {Description="Seleziona la cartella di CloudCompare",SelectedPath=folder.Text})if(dialog.ShowDialog(this)==DialogResult.OK)folder.Text=dialog.SelectedPath;};
            logs.Click+=delegate{Process.Start(new ProcessStartInfo("notepad.exe","\""+engine.LogPath+"\"") {UseShellExecute=true});};
            check.Click+=delegate{try{engine.Check(folder.Text);MessageBox.Show(this,"Host e pacchetto compatibili. Salvare il lavoro e chiudere CloudCompare prima di installare.","Verifica ALiS",MessageBoxButtons.OK,MessageBoxIcon.Information);}catch(Exception e){engine.Say(e.Message);MessageBox.Show(this,e.Message,"Verifica non superata",MessageBoxButtons.OK,MessageBoxIcon.Warning);}};
            install.Click+=delegate{InstallNow();};
            FormClosing+=delegate(object sender,FormClosingEventArgs args){if(busy){args.Cancel=true;MessageBox.Show(this,"Attendere la verifica o il ripristino prima di chiudere.");}};
            Shown+=delegate{engine.Say("Selezionare la cartella esistente. CloudCompare deve essere chiuso.\r\nLog: "+engine.LogPath);if(apply)InstallNow();};
        }
        void InstallNow() {
            if(busy)return;string target=folder.Text;
            try {
                target=Engine.CheckHost(target);
                if(Engine.ProtectedFolder(target)&&!Engine.Administrator) {
                    // Only a user's explicit Install click can request elevation.
                    Process.Start(new ProcessStartInfo(Application.ExecutablePath,"--apply --target \""+target+"\""){UseShellExecute=true,Verb="runas"});Close();return;
                }
            }catch(Exception error){MessageBox.Show(this,error.Message,"Impossibile procedere",MessageBoxButtons.OK,MessageBoxIcon.Warning);return;}
            busy=true;install.Enabled=false;check.Enabled=false;browse.Enabled=false;folder.Enabled=false;
            Task.Factory.StartNew(delegate{return engine.Install(target);}).ContinueWith(task=>{
                busy=false;install.Enabled=true;check.Enabled=true;browse.Enabled=true;folder.Enabled=true;
                if(task.IsFaulted){MessageBox.Show(this,task.Exception.GetBaseException().Message+"\r\nLog: "+engine.LogPath,"Errore",MessageBoxButtons.OK,MessageBoxIcon.Error);return;}
                var r=task.Result;MessageBox.Show(this,r.success?"ALiS 5.21 installato e verificato.\r\nOra puoi riaprire CloudCompare e il progetto BIN.\r\nBackup: "+r.backup:r.error+"\r\n"+(r.rollback_complete?"File precedenti ripristinati/conservati.":"Ripristino incompleto: consultare backup e log.")+"\r\nLog: "+engine.LogPath,r.success?"Aggiornamento completato":"Aggiornamento non completato",MessageBoxButtons.OK,r.success?MessageBoxIcon.Information:MessageBoxIcon.Error);
            },TaskScheduler.FromCurrentSynchronizationContext());
        }
    }
    static class Program {
        [STAThread] static int Main(string[] args) {
            bool silent=false,apply=false,selfTest=false;string target=null,log=null;
            try {
                for(int i=0;i<args.Length;i++)switch(args[i]) {
                    case "--silent":silent=true;break;case "--apply":apply=true;break;case "--self-test":selfTest=true;break;
                    case "--target":if(++i==args.Length)throw new ArgumentException("Manca la cartella dopo --target");target=args[i];break;
                    case "--log":if(++i==args.Length)throw new ArgumentException("Manca il percorso dopo --log");log=args[i];break;
                    default:throw new ArgumentException("Argomento non riconosciuto: "+args[i]);
                }
                if(log==null)log=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"ALiS","InstallerLogs","update-521-r3-"+DateTime.UtcNow.ToString("yyyyMMdd-HHmmss")+"-"+Guid.NewGuid().ToString("N")+".log");
                using(var engine=new Engine(log)) {
                    if(selfTest){engine.ReadPayload(Path.Combine(Path.GetTempPath(),"ALiS-readonly-selftest"));engine.Say("SELFTEST PASS: embedded ZIP and all payload hashes verified; no host modified.");return 0;}
                    if(silent){if(target==null)throw new ArgumentException("La modalita --silent richiede --target esplicito; non richiede elevazione automatica.");var result=engine.Install(target);return result.success?0:result.rollback_complete?2:3;}
                    Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);Application.Run(new Wizard(engine,target,apply));return 0;
                }
            }catch(Exception error){if(!silent)MessageBox.Show(error.Message,"ALiS installer",MessageBoxButtons.OK,MessageBoxIcon.Error);return 4;}
        }
    }
}

