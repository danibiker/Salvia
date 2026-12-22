#!/usr/bin/perl
# gendll.pl cores.txt [dir]
# Genera <core>_dll.vcxproj y coredll.sln (los cores de Release_dynamic) en dir
# (por defecto, el de este script) a partir de cores.txt: una linea por core
#   nombre|guid|lib Xbox|dir lib Xbox|lib Win32|dir lib Win32|CRT Win32|libs extra Xbox|libs extra Win32|marcas
# marcas (separadas por espacios):
#   d3d       la DLL de la 360 usa el proxy de Direct3D (d3d9proxy\d3d9proxy.txt):
#             enlaza coredll_d3d9.lib (no d3d9, d3dx9 ni xgraphics) y exporta el 101
#   chd       el core usa libs\libchdr (libchdr.lib)
#   shutdown  el core tiene salvia_core_shutdown (ordinal 102, coredll_abi.h)
# con los directorios relativos a la raiz de Salvia. Sin lib en una plataforma,
# ese core no se compila para ella en coredll.sln.
use strict; use warnings;
use File::Basename qw(dirname);
my ($tsv, $out) = @ARGV;
die "uso: gendll.pl cores.txt [dir]\n" unless defined $tsv;
$out = dirname($0) unless defined $out;
open(my $t, '<', $tsv) or die; my @cores;
while (<$t>) { s/\r?\n$//; next if /^\s*(#|$)/; my @f = split /\|/, $_, -1; push @cores, \@f; } close $t;
# /LTCG solo si en la DLL entra algun objeto compilado con /GL: si sobra, el
# enlazador avisa "/LTCG specified but no code generation required", y si falta,
# "restarting link with /LTCG".  Lo hay si la biblioteca del core tiene alguno,
# o si usa algo de zlib.lib o minizip.lib de libs\, que estan compiladas con /GL.
# Se mira en las propias bibliotecas; si la del core aun no esta compilada, se
# supone que si (la mayoria lo estan).
my $salvia = dirname($0) . '/../..';
sub armap {   # simbolos publicos del indice de un .lib
  my ($f) = @_; my ($m, $h, $d);
  open my $F, '<:raw', $f or return (); read $F, $m, 8; read $F, $h, 60;
  my $size = substr($h, 48, 10) + 0; read $F, $d, $size; close $F;
  my $n = unpack('N', substr($d, 0, 4)); my @names = split /\0/, substr($d, 4 + 4 * $n);
  return map { $_ => 1 } @names[0 .. $n - 1];
}
sub libscan { # (hay objetos /GL, {simbolos externos sin definir en la biblioteca})
  my ($f) = @_; my (%u, %d);
  open my $F, '<:raw', $f or return (undef, {});
  my ($m, $h, $o); read $F, $m, 8; my $pos = 8; my $size = -s $f;
  while ($pos + 60 <= $size) {
    seek $F, $pos, 0; read $F, $h, 60; my $name = substr($h, 0, 16); $name =~ s/\s+$//;
    my $len = substr($h, 48, 10) + 0;
    if ($name ne '/' && $name ne '//') {
      read $F, $o, $len; my ($a, $b) = unpack('vv', $o);
      if ($a == 0 && $b == 0xFFFF) { close $F; return (1, {}) }
      my ($mach, $nsec, $ts, $symp, $nsym) = unpack('vvVVV', $o); my $strt = $symp + 18 * $nsym;
      for (my $i = 0; $i < $nsym; ) {
        my ($n8, $val, $sec, $type, $cls, $aux) = unpack('a8Vsvcc', substr($o, $symp + 18 * $i, 18));
        my $nm; if (substr($n8, 0, 4) eq "\0\0\0\0") { ($nm) = split /\0/, substr($o, $strt + unpack('V', substr($n8, 4, 4)), 512) } else { ($nm) = split /\0/, $n8 }
        if ($cls == 2) { if ($sec == 0 && $val == 0) { $u{$nm} = 1 } else { $d{$nm} = 1 } }
        $i += 1 + $aux;
      }
    }
    $pos += 60 + $len; $pos++ if $pos % 2;
  }
  close $F; delete @u{keys %d}; return (0, \%u);
}
sub ltcg {
  my ($dir, $lib, $plat, $chd) = @_;
  return '' unless $lib ne '';
  (my $f = "$salvia/$dir/$lib") =~ tr{\\}{/};
  unless (-f $f) { print "  (sin compilar: $dir\\$lib, se enlaza con /LTCG)\n"; return 'true' }
  my ($gl, $und) = libscan($f);
  return 'true' if $gl;
  for my $extra ("libs/zlib/Release/$plat/zlib.lib", "libs/minizip/Release/$plat/minizip.lib",
                 $chd ? "libs/libchdr/Release/$plat/libchdr.lib" : ()) {
    if ($extra =~ /libchdr/) { my ($g) = libscan("$salvia/$extra"); next unless $g }
    my %pub = armap("$salvia/$extra");
    return 'true' if grep { $pub{$_} } keys %$und;
  }
  return 'false';
}
my $compat = 'D2A422EE-58FF-447B-AEED-00926E620485';
my $d3d9proxy = '4F61DCC6-7875-4F75-9FB6-78464318F61F';
my @sln;
for my $c (@cores) {
  my ($name, $guid, $xlib, $xdir, $wlib, $wdir, $crt, $xextra, $wextra, $flags) = @$c;
  my %flag = map { $_ => 1 } split ' ', (defined $flags ? $flags : '');
  $xextra = defined $xextra && $xextra ne '' ? "$xextra;" : '';
  $wextra = defined $wextra && $wextra ne '' ? "$wextra;" : '';
  my ($xopts, $wopts) = ('', '');
  my ($xltcg, $wltcg) = (ltcg($xdir, $xlib, 'Xbox 360', $flag{chd}), ltcg($wdir, $wlib, 'Win32', $flag{chd}));
  my ($xchddir, $wchddir) = map { $flag{chd} ? "\$(SALVIA_DIR)libs\\libchdr\\Release\\$_;" : '' } ('Xbox 360', 'Win32');
  my $chdlib = $flag{chd} ? 'libchdr.lib;' : '';
  if ($flag{d3d}) {
    $xextra = "coredll_d3d9.lib;$xextra";
    $xopts .= '/EXPORT:salvia_set_d3d9_table,@101 ';
    # Que no entre ningun d3d9, d3dx9 ni xgraphics por las directivas de los
    # objetos del core: lo que no este en el proxy tiene que dar error al
    # enlazar, no una segunda copia de Direct3D (d3dx9 y xgraphics tiran de
    # internas de d3d9.lib; ver d3d9proxy\d3d9proxy.txt).
    $xopts .= '/NODEFAULTLIB:d3d9.lib /NODEFAULTLIB:d3d9ltcg.lib /NODEFAULTLIB:d3d9i.lib /NODEFAULTLIB:d3d9d.lib ';
    $xopts .= '/NODEFAULTLIB:d3dx9.lib /NODEFAULTLIB:d3dx9i.lib /NODEFAULTLIB:d3dx9d.lib /NODEFAULTLIB:xgraphics.lib /NODEFAULTLIB:xgraphicsd.lib ';
  }
  if ($flag{shutdown}) {
    $xopts .= '/EXPORT:salvia_core_shutdown,@102 ';
    $wopts .= '/EXPORT:salvia_core_shutdown,@102 ';
  }
  my $proj = lc($name) . "_dll";
  die "$name: sin guid\n" unless $guid;
  $crt ||= 'MultiThreaded';
  my $wignore = $crt eq 'MultiThreadedDLL' ? 'LIBCMT.lib;LIBCPMT.lib' : '';
  my $hasX = $xlib ne ''; my $hasW = $wlib ne '';
  my @plat; push @plat, 'Xbox 360' if $hasX; push @plat, 'Win32' if $hasW;
  my $xdirv = $hasX ? "\$(SALVIA_DIR)$xdir\\" : '';
  my $wdirv = $hasW ? "\$(SALVIA_DIR)$wdir\\" : '';
  my $outs = '';
  $outs .= "      - Xbox 360: build\\coredll\\Release\\Xbox 360\\$name.dll -> copiar a cores\\ en la consola (imagen XEX)\n" if $hasX;
  $outs .= "      - Win32:    se copia sola a DistroWin\\cores\\$name.dll\n" if $hasW;
  my $only = (@plat == 1) ? "\n    Solo hay biblioteca del core para $plat[0]: la otra plataforma no se\n    compila en coredll.sln.\n" : '';
  my $x = <<"EOT";
<?xml version="1.0" encoding="utf-8"?>
<Project DefaultTargets="Build" ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <!--
    Core $name como DLL para la configuracion Release_dynamic de Salvia.
    Generado con gendll.pl desde cores.txt: cambiar alli y regenerar.

    Enlaza la biblioteca de siempre del core (la misma que la configuracion
    de Salvia de ese core; compilarla antes) con libretro_core.def, que
    exporta las retro_* por ordinal. La salida se llama como el ejecutable
    del core en los .cfg de config ($name), que es como la busca Salvia en
    cores\\:
$outs$only
    zlib.lib y minizip.lib (libs\\), y en la 360 coredll_compat.lib (compat\\:
    getenv, gethostbyname...), van detras por si el core los usaba de Salvia:
    el enlazador solo los mira si queda algo sin resolver.
    Win32 se enlaza con el CRT de la biblioteca del core (CORE_CRT); con el de
    DLL se ignoran LIBCMT y LIBCPMT, como en Salvia.vcxproj.
  -->
  <ItemGroup Label="ProjectConfigurations">
    <ProjectConfiguration Include="Release|Win32">
      <Configuration>Release</Configuration>
      <Platform>Win32</Platform>
    </ProjectConfiguration>
    <ProjectConfiguration Include="Release|Xbox 360">
      <Configuration>Release</Configuration>
      <Platform>Xbox 360</Platform>
    </ProjectConfiguration>
  </ItemGroup>
  <PropertyGroup Label="Globals">
    <ProjectName>$proj</ProjectName>
    <ProjectGuid>{$guid}</ProjectGuid>
    <RootNamespace>$proj</RootNamespace>
    <Keyword>Win32Proj</Keyword>
  </PropertyGroup>
  <PropertyGroup Label="UserMacros">
    <CORE_NAME>$name</CORE_NAME>
    <SALVIA_DIR>\$(MSBuildProjectDirectory)\\..\\..\\</SALVIA_DIR>
  </PropertyGroup>
  <Import Project="\$(VCTargetsPath)\\Microsoft.Cpp.Default.props" />
  <PropertyGroup Condition="'\$(Platform)'=='Xbox 360'">
    <CORE_LIB>$xlib</CORE_LIB>
    <CORE_LIB_DIR>$xdirv</CORE_LIB_DIR>
    <CORE_LIBS_EXTRA>$xextra</CORE_LIBS_EXTRA>
    <CORE_LINK_OPTIONS>$xopts</CORE_LINK_OPTIONS>
    <CORE_LTCG>$xltcg</CORE_LTCG>
    <!-- El PE y su .lib se quedan en obj; a CORE_OUT_DIR solo va la imagen XEX -->
    <CORE_OUT_DIR>\$(SALVIA_DIR)build\\coredll\\\$(Configuration)\\\$(Platform)\\</CORE_OUT_DIR>
    <OutDir>\$(SALVIA_DIR)build\\coredll\\obj\\\$(CORE_NAME)\\\$(Configuration)\\\$(Platform)\\</OutDir>
  </PropertyGroup>
  <PropertyGroup Condition="'\$(Platform)'=='Win32'">
    <CORE_LIB>$wlib</CORE_LIB>
    <CORE_LIB_DIR>$wdirv</CORE_LIB_DIR>
    <CORE_CRT>$crt</CORE_CRT>
    <CORE_LIBS_EXTRA>$wextra</CORE_LIBS_EXTRA>
    <CORE_LINK_OPTIONS>$wopts</CORE_LINK_OPTIONS>
    <CORE_LTCG>$wltcg</CORE_LTCG>
    <CORE_IGNORE_LIBS>$wignore</CORE_IGNORE_LIBS>
    <CORE_OUT_DIR>\$(SALVIA_DIR)build\\coredll\\\$(Configuration)\\\$(Platform)\\</CORE_OUT_DIR>
    <OutDir>\$(CORE_OUT_DIR)</OutDir>
  </PropertyGroup>
  <!-- Antes de Microsoft.Cpp.props: el toolset de la 360 calcula ahi TargetPath
       y la salida del enlazador con OutDir y TargetName. -->
  <PropertyGroup>
    <IntDir>\$(SALVIA_DIR)build\\coredll\\obj\\\$(CORE_NAME)\\\$(Configuration)\\\$(Platform)\\</IntDir>
    <TargetName>\$(CORE_NAME)</TargetName>
  </PropertyGroup>
  <PropertyGroup Condition="'\$(Configuration)|\$(Platform)'=='Release|Win32'" Label="Configuration">
    <ConfigurationType>DynamicLibrary</ConfigurationType>
    <CharacterSet>MultiByte</CharacterSet>
    <WholeProgramOptimization>false</WholeProgramOptimization>
  </PropertyGroup>
  <PropertyGroup Condition="'\$(Configuration)|\$(Platform)'=='Release|Xbox 360'" Label="Configuration">
    <ConfigurationType>DynamicLibrary</ConfigurationType>
    <CharacterSet>MultiByte</CharacterSet>
    <UseOfAtl>false</UseOfAtl>
  </PropertyGroup>
  <Import Project="\$(VCTargetsPath)\\Microsoft.Cpp.props" />
  <ImportGroup Label="ExtensionSettings" />
  <ImportGroup Condition="'\$(Configuration)|\$(Platform)'=='Release|Win32'" Label="PropertySheets">
    <Import Project="\$(UserRootDir)\\Microsoft.Cpp.\$(Platform).user.props" Condition="exists('\$(UserRootDir)\\Microsoft.Cpp.\$(Platform).user.props')" Label="LocalAppDataPlatform" />
  </ImportGroup>
  <ImportGroup Condition="'\$(Configuration)|\$(Platform)'=='Release|Xbox 360'" Label="PropertySheets">
    <Import Project="\$(UserRootDir)\\Microsoft.Cpp.\$(Platform).user.props" Condition="exists('\$(UserRootDir)\\Microsoft.Cpp.\$(Platform).user.props')" Label="LocalAppDataPlatform" />
  </ImportGroup>
  <PropertyGroup>
    <_ProjectFileVersion>10.0.30319.1</_ProjectFileVersion>
    <LinkIncremental>false</LinkIncremental>
  </PropertyGroup>
  <PropertyGroup Condition="'\$(Configuration)|\$(Platform)'=='Release|Xbox 360'">
    <ImageXexOutput>\$(CORE_OUT_DIR)\$(TargetName).dll</ImageXexOutput>
  </PropertyGroup>
  <ItemDefinitionGroup Condition="'\$(Configuration)|\$(Platform)'=='Release|Win32'">
    <ClCompile>
      <WarningLevel>Level3</WarningLevel>
      <Optimization>MaxSpeed</Optimization>
      <RuntimeLibrary>\$(CORE_CRT)</RuntimeLibrary>
      <PreprocessorDefinitions>WIN32;NDEBUG;_WINDOWS;%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <AdditionalIncludeDirectories>\$(SALVIA_DIR)src\\libretro;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
      <BufferSecurityCheck>false</BufferSecurityCheck>
    </ClCompile>
    <Link>
      <SubSystem>Windows</SubSystem>
      <GenerateDebugInformation>true</GenerateDebugInformation>
      <OptimizeReferences>true</OptimizeReferences>
      <EnableCOMDATFolding>true</EnableCOMDATFolding>
      <!-- CORE_LTCG: si la biblioteca del core tiene objetos /GL (ver gendll.pl) -->
      <LinkTimeCodeGeneration Condition="'\$(CORE_LTCG)'=='true'">UseLinkTimeCodeGeneration</LinkTimeCodeGeneration>
      <ModuleDefinitionFile>libretro_core.def</ModuleDefinitionFile>
      <AdditionalLibraryDirectories>\$(CORE_LIB_DIR);\$(SALVIA_DIR)libs\\zlib\\Release\\Win32;\$(SALVIA_DIR)libs\\minizip\\Release\\Win32;\$(DXSDK_DIR)Lib\\x86;$wchddir%(AdditionalLibraryDirectories)</AdditionalLibraryDirectories>
      <AdditionalDependencies>\$(CORE_LIB);\$(CORE_LIBS_EXTRA)zlib.lib;minizip.lib;$chdlib%(AdditionalDependencies)</AdditionalDependencies>
      <IgnoreSpecificDefaultLibraries>\$(CORE_IGNORE_LIBS);%(IgnoreSpecificDefaultLibraries)</IgnoreSpecificDefaultLibraries>
      <AdditionalOptions>\$(CORE_LINK_OPTIONS)%(AdditionalOptions)</AdditionalOptions>
    </Link>
    <PostBuildEvent>
      <Command>if not exist "\$(SALVIA_DIR)DistroWin\\cores" mkdir "\$(SALVIA_DIR)DistroWin\\cores"
copy /Y "\$(OutDir)\$(TargetName)\$(TargetExt)" "\$(SALVIA_DIR)DistroWin\\cores\\"</Command>
    </PostBuildEvent>
  </ItemDefinitionGroup>
  <ItemDefinitionGroup Condition="'\$(Configuration)|\$(Platform)'=='Release|Xbox 360'">
    <ClCompile>
      <WarningLevel>Level3</WarningLevel>
      <Optimization>Full</Optimization>
      <FavorSizeOrSpeed>Speed</FavorSizeOrSpeed>
      <StringPooling>true</StringPooling>
      <FunctionLevelLinking>true</FunctionLevelLinking>
      <RuntimeLibrary>MultiThreaded</RuntimeLibrary>
      <IntrinsicFunctions>true</IntrinsicFunctions>
      <PreprocessorDefinitions>NDEBUG;_XBOX;%(PreprocessorDefinitions)</PreprocessorDefinitions>
      <AdditionalIncludeDirectories>\$(SALVIA_DIR)src\\libretro;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>
      <BufferSecurityCheck>false</BufferSecurityCheck>
      <DebugInformationFormat>ProgramDatabase</DebugInformationFormat>
    </ClCompile>
    <Link>
      <!-- Como el ejemplo DynamicLinkLibrary del SDK: punto de entrada de la
           biblioteca C para DLL, y la marca del kernel con el que se compila. -->
      <AdditionalOptions>/ignore:4089 /dll /entry:"_DllMainCRTStartup" /include:"XboxKrnlBuildNumber" \$(CORE_LINK_OPTIONS)%(AdditionalOptions)</AdditionalOptions>
      <AdditionalLibraryDirectories>\$(CORE_LIB_DIR);\$(SALVIA_DIR)libs\\zlib\\Release\\Xbox 360;\$(SALVIA_DIR)libs\\minizip\\Release\\Xbox 360;\$(CORE_OUT_DIR);$xchddir%(AdditionalLibraryDirectories)</AdditionalLibraryDirectories>
      <AdditionalDependencies>\$(CORE_LIB);\$(CORE_LIBS_EXTRA)zlib.lib;minizip.lib;coredll_compat.lib;${chdlib}libcmt.lib;xapilib.lib;xboxkrnl.lib;%(AdditionalDependencies)</AdditionalDependencies>
      <GenerateDebugInformation>true</GenerateDebugInformation>
      <OptimizeReferences>true</OptimizeReferences>
      <EnableCOMDATFolding>true</EnableCOMDATFolding>
      <!-- CORE_LTCG: si la biblioteca del core tiene objetos /GL (ver gendll.pl) -->
      <LinkTimeCodeGeneration Condition="'\$(CORE_LTCG)'=='true'">UseLinkTimeCodeGeneration</LinkTimeCodeGeneration>
      <!-- Las imagenes de la 360 no se reubican al cargar: cada DLL va en su
           direccion base, y la imagen entera tiene que acabar antes de
           0x8C000000. La del enlazador (0x88000000) solo deja 64 MB y puae
           (76 MB) y puae2021 (65 MB) fallaban con el error 487. Salvia acaba
           en ~0x82920000, asi que desde 0x84000000 hay 128 MB para el core. -->
      <BaseAddress>0x84000000</BaseAddress>
      <SetChecksum>true</SetChecksum>
      <ModuleDefinitionFile>libretro_core.def</ModuleDefinitionFile>
    </Link>
    <ImageXex>
      <ConfigurationFile>
      </ConfigurationFile>
      <AdditionalSections>
      </AdditionalSections>
    </ImageXex>
  </ItemDefinitionGroup>
  <ItemGroup>
    <ClCompile Include="coredll.c" />
    <None Include="libretro_core.def" />
  </ItemGroup>
  <Import Project="\$(VCTargetsPath)\\Microsoft.Cpp.targets" />
  <ImportGroup Label="ExtensionTargets" />
</Project>
EOT
  $x =~ s/\r*\n/\r\n/g;
  open(my $o, '>:raw', "$out/$proj.vcxproj") or die; print $o $x; close $o;
  push @sln, [$proj, $guid, $hasW, $hasX, $flag{d3d} ? 1 : 0];
}
my $s = "\x{FEFF}\nMicrosoft Visual Studio Solution File, Format Version 11.00\n# Visual Studio 2010\n";
$s .= "Project(\"{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}\") = \"coredll_compat\", \"compat\\coredll_compat.vcxproj\", \"{$compat}\"\nEndProject\n";
$s .= "Project(\"{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}\") = \"coredll_d3d9\", \"d3d9proxy\\coredll_d3d9.vcxproj\", \"{$d3d9proxy}\"\nEndProject\n";
for my $p (@sln) {
  $s .= "Project(\"{8BC9CEB8-8B4A-11D0-8D11-00A0C91BC942}\") = \"$p->[0]\", \"$p->[0].vcxproj\", \"{$p->[1]}\"\n";
  if ($p->[3]) {
    $s .= "\tProjectSection(ProjectDependencies) = postProject\n\t\t{$compat} = {$compat}\n";
    $s .= "\t\t{$d3d9proxy} = {$d3d9proxy}\n" if $p->[4];
    $s .= "\tEndProjectSection\n";
  }
  $s .= "EndProject\n";
}
$s .= "Global\n\tGlobalSection(SolutionConfigurationPlatforms) = preSolution\n\t\tRelease|Win32 = Release|Win32\n\t\tRelease|Xbox 360 = Release|Xbox 360\n\tEndGlobalSection\n\tGlobalSection(ProjectConfigurationPlatforms) = postSolution\n";
$s .= "\t\t{$compat}.Release|Win32.ActiveCfg = Release|Win32\n\t\t{$compat}.Release|Xbox 360.ActiveCfg = Release|Xbox 360\n\t\t{$compat}.Release|Xbox 360.Build.0 = Release|Xbox 360\n";
$s .= "\t\t{$d3d9proxy}.Release|Win32.ActiveCfg = Release|Win32\n\t\t{$d3d9proxy}.Release|Xbox 360.ActiveCfg = Release|Xbox 360\n\t\t{$d3d9proxy}.Release|Xbox 360.Build.0 = Release|Xbox 360\n";
for my $p (@sln) {
  my $g = "{$p->[1]}";
  $s .= "\t\t$g.Release|Win32.ActiveCfg = Release|Win32\n";
  $s .= "\t\t$g.Release|Win32.Build.0 = Release|Win32\n" if $p->[2];
  $s .= "\t\t$g.Release|Xbox 360.ActiveCfg = Release|Xbox 360\n";
  $s .= "\t\t$g.Release|Xbox 360.Build.0 = Release|Xbox 360\n" if $p->[3];
}
$s .= "\tEndGlobalSection\n\tGlobalSection(SolutionProperties) = preSolution\n\t\tHideSolutionNode = FALSE\n\tEndGlobalSection\nEndGlobal\n";
$s =~ s/\r*\n/\r\n/g;
open(my $o, '>:raw:encoding(UTF-8)', "$out/coredll.sln") or die; print $o $s; close $o;
print scalar(@sln), " proyectos\n";
