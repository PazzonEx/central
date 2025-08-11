/*
 * CENTRAL DE CONTROLE CONTRA INCÊNDIO PARA COIFAS - UPFIRE
 * ESP32 38 Pinos - Versão COMPLETA FINAL CORRIGIDA
 * Sistema completo com áudio dual-core, login, admin, OTA e Firebase
 * Desenvolvido por: UPFIRE - Proteção Contra Incêndio
 * Versão: 1.0.0 - Dezembro 2024
 */

// ==================== BIBLIOTECAS ====================
#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <time.h>
#include "SPIFFS.h"
#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>

// ==================== CONFIGURAÇÕES DISPLAY ====================
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ==================== DEFINIÇÕES DE PINOS ====================
// Entradas Analógicas
#define PIN_TERMOSTATO_1    34
#define PIN_TERMOSTATO_2    35    
#define PIN_TERMOSTATO_3    36
#define PIN_SENSOR_GAS      5

// Entradas Digitais
#define PIN_BOTAO_COIFA1    32
#define PIN_BOTAO_COIFA2    3
#define PIN_BOTAO_COIFA3    26
#define PIN_EXAUSTORES_FB   27

// Botões Touch
#define PIN_TOUCH_MENU      12
#define PIN_TOUCH_CONFIG    13

// Saídas Relé
#define PIN_VALVULA_GAS1    14
#define PIN_VALVULA_GAS2    15
#define PIN_VALVULA_GAS3    16
#define PIN_SAPONIF_COIFA1  17
#define PIN_SAPONIF_COIFA2  18
#define PIN_SAPONIF_COIFA3  19
#define PIN_CO2             23
#define PIN_DAMPERS         0
#define PIN_SIRENE          4
#define PIN_EXAUSTOR_CTRL   33
#define PIN_CONTATO_SECO1   2

// Sistema de Áudio
#define DAC_PIN             25
#define AUDIO_CHUNK_SIZE    512
#define SAMPLE_DELAY_US     14

// ==================== CONFIGURAÇÕES FIREBASE ====================
struct FirebaseConfig {
  String projectId = "central-upfire";
  String apiKey = "AIzaSyC6VJWYa-mjm8tV353ihUxCzPRe7aLQOCU";
  String databaseURL = "https://central-upfire-default-rtdb.firebaseio.com";
  String storageBucket = "central-upfire.firebasestorage.app";
  
  // Tokens de autenticação
  String authToken = "";
  String refreshToken = "";
  unsigned long tokenExpires = 0;
  
  // Estados de conexão
  bool conectado = false;
  bool tentandoConectar = false;
  int tentativasConexao = 0;
  unsigned long ultimaTentativa = 0;
  
  // Controle de envios
  unsigned long ultimoEnvio = 0;
  unsigned long ultimoSync = 0;
  unsigned long ultimoPing = 0;
  
  // Intervalos
  const unsigned long intervalEnvio = 30000;     // 30s
  const unsigned long intervalSync = 300000;     // 5min
  const unsigned long intervalPing = 60000;      // 1min
  const unsigned long timeoutTentativa = 15000;  // 15s
  const int maxTentativas = 5;
};

// ==================== IDENTIFICAÇÃO DA CENTRAL ====================
struct CentralID {
  String id = "";
  String nomeEstabelecimento = "";  // Nome da loja/estabelecimento
  String cliente = "";
  String local = "";
  String senhaCliente = "";         // Senha para o cliente acessar o app
  String versaoFirmware = "1.0.0";
  String macAddress = "";
  String chipId = "";
  bool registrada = false;
  bool nomeConfigurado = false;     // Indica se o nome foi configurado
  unsigned long timestampInstalacao = 0;
};

// ==================== CONFIGURAÇÕES DE SEGURANÇA ====================
struct SecurityConfig {
  const String senhaWeb = "123upfire456";     // Senha fixa para acessar página web
  bool webLogado = false;                     // Estado do login na web
  unsigned long tempoLogin = 0;               // Timestamp do último login
  const unsigned long tempoExpiraLogin = 3600000; // Login expira em 1 hora
  String sessionToken = "";                   // Token da sessão
};

// ==================== SISTEMA FIREBASE ADMIN ====================
struct FirebaseAdmin {
  bool comandoPendente = false;
  String tipoComando = "";
  String parametros = "";
  unsigned long timestampComando = 0;
  String resultadoComando = "";
  bool resultadoEnviado = false;
  
  // Controle remoto
  bool permitirControleRemoto = true;
  String ultimoComandoExecutado = "";
  unsigned long ultimaVerificacaoComandos = 0;
  const unsigned long intervalComandos = 5000; // Verifica a cada 5s
};

// ==================== SISTEMA OTA ====================
struct OTASystem {
  String versaoDisponivel = "";
  String urlBinario = "";
  String changelogUpdate = "";
  bool updateDisponivel = false;
  bool updateEmAndamento = false;
  bool updateObrigatorio = false;
  int progressoUpdate = 0;
  String statusUpdate = "";
  unsigned long ultimaVerificacao = 0;
  unsigned long timestampUpdate = 0;
  const unsigned long intervalVerificacao = 300000; // 5 min
  
  // Configuração OTA
  bool otaHabilitado = true;
  bool autoUpdate = false; // Se true, faz update automático
  String servidorOTA = "https://github.com/seu-usuario/upfire-firmware/releases/latest/download/";
};

// ==================== HISTÓRICO DE EVENTOS ====================
struct EventoAlarme {
  unsigned long timestamp;
  String tipo; // "TERMOSTATO", "BOTOEIRA", "SENSOR_GAS"
  int coifa;
  String detalhes;
  bool extincaoAtivada;
  unsigned long duracaoAlarme;
  bool enviado = false;
};

struct EventoGas {
  unsigned long timestamp;
  String tipo; // "LIGADO", "DESLIGADO", "EXTRA_ADICIONADA"
  int horasExtras;
  String motivo; // "HORARIO", "MANUAL", "MANUTENCAO"
  bool enviado = false;
};

// ==================== BUFFER DE EVENTOS ====================
struct BufferEventos {
  EventoAlarme alarmes[10];
  EventoGas gas[20];
  int indexAlarme = 0;
  int indexGas = 0;
  int totalAlarmes = 0;
  int totalGas = 0;
};

// ==================== CONFIGURAÇÕES WIFI ====================
const char* AP_SSID = "CENTRAL-UPFIRE";
const char* AP_PASS = "123456789";
const IPAddress AP_IP(192, 168, 4, 1);
const IPAddress AP_GATEWAY(192, 168, 4, 1);
const IPAddress AP_SUBNET(255, 255, 255, 0);
// ==================== OBJETOS GLOBAIS ====================
WebServer server(80);
DNSServer dnsServer;
Preferences preferences;
TaskHandle_t audioTaskHandle;

// ==================== ENUMERAÇÕES ====================
enum TelaAtual {
  TELA_STATUS = 0,
  TELA_HORARIO,
  TELA_WIFI,
  TELA_GAS_TEMPO,
  TELA_CONFIG,
  TELA_MANUTENCAO,
  TELA_ALARME,
  TELA_TOTAL
};

// ==================== ESTRUTURAS DE DADOS ====================
struct SystemState {
  // Estados principais
  bool sistemaAtivo = false;
  bool alarmeAtivo = false;
  bool gasLiberado = false;
  bool exaustoresLigados = false;
  bool sensorGasAtivo = false;
  bool emergenciaManual = false;
  bool sireneAtiva = false;
  bool wifiConectado = false;
  bool audioAtivo = false;
  bool contagem30s = false;
  bool contagem10s = false;
  bool exaustorDesligado = false;
  bool gasHorarioAtivo = false;
  bool dampersAbertos = false;
  
  // Estados das entradas (debug)
  bool termostato1 = false;
  bool termostato2 = false;
  bool termostato3 = false;
  bool botaoCoifa1 = false;
  bool botaoCoifa2 = false;
  bool botaoCoifa3 = false;
  bool feedbackExaustor = false;
  
  // Variáveis de controle
  int coifaAcionada = 0;
  int horasGasExtras = 0;
  unsigned long tempoInicioAlarme = 0;
  unsigned long tempoPulsoDampers = 0;
  unsigned long tempoResetWifi = 0;
  unsigned long tempoProximoAudio = 0;
  unsigned long ultimoCheckHorario = 0;
};

struct Config {
  // Configurações de hardware
  int numCoifas = 3;
  int numSaponificantes = 3;
  int numValvulasGas = 3;
  int delayAcionamento = 30;
  int pulsoDampers = 5;
  
  // Configurações de operação
  bool modoCoifasSeparadas = false;
  bool contatosSecosAtivos = true;
  bool audioHabilitado = true;
  
  // Horários do gás
  int horaLigarGas = 7;
  int horaDesligarGas = 23;
  
  // Manutenção (dias desde 1/1/2000)
  unsigned long vencimentoSaponificante = 0;
  unsigned long vencimentoCO2 = 0;
  unsigned long proximaPreventiva = 0;
  
  // WiFi
  String wifiSSID = "";
  String wifiPassword = "";
};

// ==================== VARIÁVEIS GLOBAIS ====================
FirebaseConfig firebase;
CentralID centralID;
BufferEventos buffer;
SecurityConfig security;
FirebaseAdmin admin;
OTASystem ota;
WiFiClientSecure clienteSecuro;
SystemState estado;
Config config;
TelaAtual telaAtual = TELA_STATUS;

// Controle de telas
unsigned long ultimaTrocaTela = 0;
unsigned long ultimoUpdateTela = 0;

// Controle de touch
bool touchMenuPressed = false;
bool touchConfigPressed = false;
unsigned long tempoTouchMenu = 0;
unsigned long tempoTouchConfig = 0;

// Sistema de áudio
volatile bool audioPlaying = false;
volatile bool stopAudio = false;
String audioAtual = "";
String proximoAudio = "";

// NTP
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = -3 * 3600;
const int daylightOffset_sec = 0;

// ==================== SISTEMA DE MONITORAMENTO DE TESTES ====================
struct TesteStatus {
  bool valvula1OK = true;
  bool valvula2OK = true;
  bool valvula3OK = true;
  bool saponif1OK = true;
  bool saponif2OK = true;
  bool saponif3OK = true;
  bool co2OK = true;
  bool sireneOK = true;
  bool dampersOK = true;
  bool exaustorOK = true;
  bool audioOK = true;
  unsigned long ultimoTeste = 0;
  int totalTestes = 0;
  int testesOK = 0;
  int testesFalha = 0;
};

TesteStatus statusTestes;

// ==================== DECLARAÇÃO DE FUNÇÕES ====================
// Setup e Loop principais
void setup();
void loop();

// Sistema de áudio
void audioTask(void *parameter);
void tocarAudio(String nomeArquivo);
void reproduzirAudioContinuo();
void pararAudio();
void verificarArquivosAudio();

// Configuração de hardware
void configurarPinos();
void desligarTodosReles();

// Leitura de sensores
void lerSensores();
void verificarHorarioGasComHistorico();

// Lógica de segurança
void processarLogicaSegurancaComHistorico();
void iniciarAlarme(int coifa, String evento);
void processarSequenciaAlarme();

// Controle de válvulas
void controlarValvulasGas();
void fecharValvulasGas();
void ativarSaponificanteCoifa(int coifa);
void ativarSaponificantesConfigurados();

// Sistema e reset
void resetarSistema();
void adicionarHoraGas();
void resetarWiFi();

// Interface touch
void processarBotoesTouch();
void trocarTela();
String obterNomeTela();
void executarAcaoTela();

// Display
void atualizarDisplay();
void mostrarTelaEmpresa();
void mostrarTelaStatus();
void mostrarTelaHorario();
void mostrarTelaWiFi();
void mostrarTelaGasTempo();
void mostrarTelaConfig();
void mostrarTelaManutencao();
void mostrarTelaAlarme();

// Configurações
void carregarConfiguracoeExpandidas();
void salvarConfiguracoeExpandidas();
void salvarDadosCentral();

// WiFi
void tentarConexaoWiFi();
void iniciarAccessPoint();

// Servidor web
void configurarServidorWebExpandido();
void handleRoot();
void handleLogin();
void handleLoginAPI();
void handleLogout();
void handleConfiguracaoInicial();
void handleEstabelecimento();
void handleClienteLogin();
void handleClienteStatusCompleto();
void handleClienteHistorico();
void handleClienteComando();
void handleAdminLogin();
void handleAdminListaCentrals();
void handleAdminComando();
void handleAdminHistorico();
void handleAdminOTA();
void handleAdminConfig();
void handleAdminConfigPost();
void handleStatus();
void handleConfigGet();
void handleConfigPost();
void handleReset();
void handleWiFiConfig();
void handleManutencao();
void handleGasExtra();
void handleWiFiReset();
void handleTeste();

// Autenticação
String gerarTokenSessao();
bool verificarLogin();
bool verificarAutenticacao();

// Firebase
bool obterTokenFirebase();
bool tentarMetodoAlternativo();
bool enviarDadosFirebase(String caminho, String dados);
void gerarIdentificacaoCentral();
bool enviarPingFirebase();
bool registrarCentralCompleta();
void adicionarEventoAlarme(String tipo, int coifa, String detalhes, bool extincaoAtivada);
void adicionarEventoGas(String tipo, String motivo, int horasExtras = 0);
bool enviarStatusTempoReal();
bool enviarEventosHistorico();
void loopFirebaseExpandido();
void inicializarFirebase();
void debugFirebase();

// Administração remota
void verificarComandosRemotos();
void executarComandoRemoto(String comando, String parametros);
void enviarResultadoComando(String resultado, bool sucesso);

// Sistema OTA
void verificarUpdateOTA();
bool executarOTA();
bool registrarUpdateDisponivel();
bool registrarInicioUpdate();
bool registrarUpdateConcluido();
bool registrarErroUpdate();

// Testes técnicos
void testeValvula(int num);
void testeSaponificante(int num);
void testeCO2();
void testeDampers();
void testeSirene();
void testeExaustor();
void testeAudioAlarme();
void testeAudio30s();
void testeAudio10s();
void testeTodasValvulas();
void testeTodosSaponificantes();
void testeSequenciaCompleta();
void testeHorarioGas();
void pararTodosTestes();
void executarDiagnosticoCompleto();
void atualizarStatusTeste(String equipamento, bool sucesso);

// APIs Firebase
void adicionarAPIFirebase();
void adicionarAPIsTeste();
// ==================== IMPLEMENTAÇÃO SETUP ====================
void setup() {
  Serial.begin(115200);
  Serial.println("=== INICIANDO CENTRAL UPFIRE COMPLETA ===");
  
  // Inicialização SPIFFS
  if (!SPIFFS.begin(false)) {
    Serial.println("SPIFFS: Tentando formatação...");
    if (!SPIFFS.begin(true)) {
      Serial.println("ERRO CRÍTICO: SPIFFS falhou!");
    }
  }
  
  verificarArquivosAudio();
  
  preferences.begin("central-upfire", false);
  carregarConfiguracoeExpandidas();
  configurarPinos();
  
  // Display com tela de empresa
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("ERRO: Display OLED não encontrado!");
  }
  
  mostrarTelaEmpresa();
  
  // Criar task de áudio no Core 0
  xTaskCreatePinnedToCore(
    audioTask,
    "AudioTask",
    4096,
    NULL,
    1,
    &audioTaskHandle,
    0  // Core 0
  );
  
  // WiFi
  if (config.wifiSSID != "" && config.wifiPassword != "") {
    tentarConexaoWiFi();
  }
  
  if (!estado.wifiConectado) {
    iniciarAccessPoint();
  }
  
  configurarServidorWebExpandido();
  inicializarFirebase();
  
  // Toca áudio de sistema ligado
  tocarAudio("inicio_sistema");
  
  Serial.println("=== SISTEMA UPFIRE OPERACIONAL ===");
  Serial.printf("Coifas: %d | Saponificantes: %d | Válvulas Gás: %d\n", 
                config.numCoifas, config.numSaponificantes, config.numValvulasGas);
  Serial.println("Áudio Dual-Core: " + String(config.audioHabilitado ? "HABILITADO" : "DESABILITADO"));
  Serial.println("Sistema Login: ATIVO - Senha: " + security.senhaWeb);
  Serial.println("Firebase Admin: " + String(admin.permitirControleRemoto ? "HABILITADO" : "DESABILITADO"));
  Serial.println("Sistema OTA: " + String(ota.otaHabilitado ? "HABILITADO" : "DESABILITADO"));
}

// ==================== IMPLEMENTAÇÃO LOOP ====================
void loop() {
  dnsServer.processNextRequest();
  server.handleClient();
  
  loopFirebaseExpandido();
  
  lerSensores();
  processarLogicaSegurancaComHistorico();
  processarBotoesTouch();
  verificarHorarioGasComHistorico();
  atualizarDisplay();
  
  // Debug Firebase a cada 30 segundos
  static unsigned long ultimoDebugFirebase = 0;
  if (millis() - ultimoDebugFirebase > 30000) {
    debugFirebase();
    ultimoDebugFirebase = millis();
  }
  
  delay(50);
}

// ==================== CONFIGURAÇÃO DE PINOS ====================
void configurarPinos() {
  // Entradas
  pinMode(PIN_TERMOSTATO_1, INPUT_PULLUP);
  pinMode(PIN_TERMOSTATO_2, INPUT_PULLUP);
  pinMode(PIN_TERMOSTATO_3, INPUT_PULLUP);
  pinMode(PIN_SENSOR_GAS, INPUT_PULLUP);
  pinMode(PIN_BOTAO_COIFA1, INPUT_PULLUP);
  pinMode(PIN_BOTAO_COIFA2, INPUT_PULLUP);
  pinMode(PIN_BOTAO_COIFA3, INPUT_PULLUP);
  pinMode(PIN_EXAUSTORES_FB, INPUT_PULLUP);
  
  // Touch
  pinMode(PIN_TOUCH_MENU, INPUT);
  pinMode(PIN_TOUCH_CONFIG, INPUT);
  
  // Saídas
  pinMode(PIN_VALVULA_GAS1, OUTPUT);
  pinMode(PIN_VALVULA_GAS2, OUTPUT);
  pinMode(PIN_VALVULA_GAS3, OUTPUT);
  pinMode(PIN_SAPONIF_COIFA1, OUTPUT);
  pinMode(PIN_SAPONIF_COIFA2, OUTPUT);
  pinMode(PIN_SAPONIF_COIFA3, OUTPUT);
  pinMode(PIN_CO2, OUTPUT);
  pinMode(PIN_DAMPERS, OUTPUT);
  pinMode(PIN_SIRENE, OUTPUT);
  pinMode(PIN_CONTATO_SECO1, OUTPUT);
  pinMode(PIN_EXAUSTOR_CTRL, OUTPUT);
  pinMode(DAC_PIN, OUTPUT);
  
  // Estado inicial - EXAUSTOR SEMPRE LIGADO
  digitalWrite(PIN_EXAUSTOR_CTRL, HIGH);
  desligarTodosReles();
  
  Serial.println("Pinos configurados - Exaustor LIGADO");
}

void desligarTodosReles() {
  // Relés normalmente fechados (HIGH = desliga)
  digitalWrite(PIN_VALVULA_GAS1, HIGH);
  digitalWrite(PIN_VALVULA_GAS2, HIGH);
  digitalWrite(PIN_VALVULA_GAS3, HIGH);
  digitalWrite(PIN_SAPONIF_COIFA1, HIGH);
  digitalWrite(PIN_SAPONIF_COIFA2, HIGH);
  digitalWrite(PIN_SAPONIF_COIFA3, HIGH);
  digitalWrite(PIN_CO2, HIGH);
  digitalWrite(PIN_DAMPERS, HIGH);
  
  // Relés normalmente abertos (LOW = desliga)
  digitalWrite(PIN_SIRENE, LOW);
  digitalWrite(PIN_CONTATO_SECO1, LOW);
  
  // Exaustor só desliga em emergência
  if (!estado.alarmeAtivo) {
    digitalWrite(PIN_EXAUSTOR_CTRL, HIGH);
    estado.exaustorDesligado = false;
  }
}

// ==================== CONFIGURAÇÕES EXPANDIDAS ====================
void carregarConfiguracoeExpandidas() {
  // Configurações originais
  config.numCoifas = preferences.getInt("numCoifas", 3);
  config.numSaponificantes = preferences.getInt("numSaponif", 3);
  config.numValvulasGas = preferences.getInt("numValvGas", 3);
  config.delayAcionamento = preferences.getInt("delayAcion", 30);
  config.pulsoDampers = preferences.getInt("pulsoDamp", 5);
  config.modoCoifasSeparadas = preferences.getBool("modoSeparado", false);
  config.contatosSecosAtivos = preferences.getBool("contatosSeco", true);
  config.audioHabilitado = preferences.getBool("audioHabilit", true);
  config.horaLigarGas = preferences.getInt("horaLigaGas", 7);
  config.horaDesligarGas = preferences.getInt("horaDesligaGas", 23);
  config.vencimentoSaponificante = preferences.getULong("vencSaponif", 0);
  config.vencimentoCO2 = preferences.getULong("vencCO2", 0);
  config.proximaPreventiva = preferences.getULong("proxPrev", 0);
  config.wifiSSID = preferences.getString("wifiSSID", "");
  config.wifiPassword = preferences.getString("wifiPassword", "");
  
  // Configurações de identificação
  centralID.nomeEstabelecimento = preferences.getString("nomeEstab", "");
  centralID.senhaCliente = preferences.getString("senhaCliente", "");
  centralID.nomeConfigurado = preferences.getBool("nomeConfig", false);
  
  // Configurações de administração
  admin.permitirControleRemoto = preferences.getBool("controleRemoto", true);
  
  // Configurações OTA
  ota.otaHabilitado = preferences.getBool("otaHabilitado", true);
  ota.autoUpdate = preferences.getBool("autoUpdate", false);
  
  Serial.println("📋 Configurações carregadas:");
  Serial.println("🏪 Estabelecimento: " + centralID.nomeEstabelecimento);
  String senhaStatus = (centralID.senhaCliente != "") ? "Configurada" : "Não configurada";
  Serial.println("🔐 Senha cliente: " + senhaStatus);
  Serial.println("🎮 Controle remoto: " + String(admin.permitirControleRemoto ? "ATIVO" : "INATIVO"));
  Serial.println("🔄 OTA: " + String(ota.otaHabilitado ? "ATIVO" : "INATIVO"));
}

void salvarConfiguracoeExpandidas() {
  // Salva configurações originais
  preferences.putInt("numCoifas", config.numCoifas);
  preferences.putInt("numSaponif", config.numSaponificantes);
  preferences.putInt("numValvGas", config.numValvulasGas);
  preferences.putInt("delayAcion", config.delayAcionamento);
  preferences.putInt("pulsoDamp", config.pulsoDampers);
  preferences.putBool("modoSeparado", config.modoCoifasSeparadas);
  preferences.putBool("contatosSeco", config.contatosSecosAtivos);
  preferences.putBool("audioHabilit", config.audioHabilitado);
  preferences.putInt("horaLigaGas", config.horaLigarGas);
  preferences.putInt("horaDesligaGas", config.horaDesligarGas);
  preferences.putULong("vencSaponif", config.vencimentoSaponificante);
  preferences.putULong("vencCO2", config.vencimentoCO2);
  preferences.putULong("proxPrev", config.proximaPreventiva);
  preferences.putString("wifiSSID", config.wifiSSID);
  preferences.putString("wifiPassword", config.wifiPassword);
  
  // Salva configurações expandidas
  preferences.putString("nomeEstab", centralID.nomeEstabelecimento);
  preferences.putString("senhaCliente", centralID.senhaCliente);
  preferences.putBool("nomeConfig", centralID.nomeConfigurado);
  preferences.putBool("controleRemoto", admin.permitirControleRemoto);
  preferences.putBool("otaHabilitado", ota.otaHabilitado);
  preferences.putBool("autoUpdate", ota.autoUpdate);
  
  Serial.println("💾 Configurações salvas com sucesso");
}

void salvarDadosCentral() {
  preferences.putString("cliente", centralID.cliente);
  preferences.putString("local", centralID.local);
  preferences.putULong("instalacao", centralID.timestampInstalacao);
  preferences.putBool("registrada", centralID.registrada);
  
  // Dados expandidos
  preferences.putString("nomeEstab", centralID.nomeEstabelecimento);
  preferences.putString("senhaCliente", centralID.senhaCliente);
  preferences.putBool("nomeConfig", centralID.nomeConfigurado);
}

// ==================== WIFI ====================
void tentarConexaoWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(config.wifiSSID.c_str(), config.wifiPassword.c_str());
  
  Serial.println("📶 Conectando WiFi: " + config.wifiSSID);
  
  int tentativas = 0;
  while (WiFi.status() != WL_CONNECTED && tentativas < 20) {
    delay(500);
    Serial.print(".");
    tentativas++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    estado.wifiConectado = true;
    Serial.println("\n✅ WiFi conectado: " + WiFi.localIP().toString());
    Serial.println("📶 RSSI: " + String(WiFi.RSSI()) + " dBm");
    
    // Configura NTP
    configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
    
    // Registra conexão WiFi
    adicionarEventoGas("WIFI_CONECTADO", config.wifiSSID);
    
    tocarAudio("gas_ativado"); // Som de sucesso
  } else {
    Serial.println("\n❌ Falha WiFi - modo AP");
    estado.wifiConectado = false;
  }
}

void iniciarAccessPoint() {
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(AP_IP, AP_GATEWAY, AP_SUBNET);
  WiFi.softAP(AP_SSID, AP_PASS);
  
  dnsServer.start(53, "*", AP_IP);
  Serial.println("📶 Access Point ativo: " + String(AP_SSID));
  Serial.println("🔐 Senha AP: " + String(AP_PASS));
  Serial.println("🌐 IP: " + AP_IP.toString());
  
  // Registra modo AP
  adicionarEventoGas("AP_MODE_ATIVO", "CONFIGURACAO");
}
// ==================== SISTEMA DE ÁUDIO DUAL-CORE ====================
void audioTask(void *parameter) {
  for(;;) {
    if (audioPlaying && !stopAudio) {
      reproduzirAudioContinuo();
    } else {
      vTaskDelay(100 / portTICK_PERIOD_MS);
    }
  }
}

void tocarAudio(String nomeArquivo) {
  if (!config.audioHabilitado) return;
  
  // Para áudio anterior
  stopAudio = true;
  vTaskDelay(50 / portTICK_PERIOD_MS);
  
  audioAtual = nomeArquivo;
  stopAudio = false;
  audioPlaying = true;
  estado.audioAtivo = true;
  
  Serial.println("🔊 Tocando (Dual-Core): " + nomeArquivo);
}

void reproduzirAudioContinuo() {
  String caminho = "/" + audioAtual + ".aud";
  File file = SPIFFS.open(caminho, FILE_READ);
  
  if (!file) {
    Serial.println("⚠️ Arquivo não encontrado: " + caminho);
    audioPlaying = false;
    estado.audioAtivo = false;
    return;
  }
  
  uint8_t buffer[256];
  unsigned long tempoInicio = millis();
  
  while (file.available() && audioPlaying && !stopAudio) {
    size_t bytesRead = file.readBytes((char*)buffer, sizeof(buffer));
    
    for (size_t i = 0; i < bytesRead && !stopAudio; i++) {
      dacWrite(DAC_PIN, buffer[i]);
      delayMicroseconds(SAMPLE_DELAY_US);
    }
    
    // Timeout de 15 segundos
    if (millis() - tempoInicio > 15000) break;
  }
  
  file.close();
  audioPlaying = false;
  estado.audioAtivo = false;
  
  // Religa sirene se necessário
  if (estado.sireneAtiva && estado.alarmeAtivo) {
    vTaskDelay(200 / portTICK_PERIOD_MS);
    digitalWrite(PIN_SIRENE, HIGH);
  }
}

void pararAudio() {
  stopAudio = true;
  audioPlaying = false;
  estado.audioAtivo = false;
}

void verificarArquivosAudio() {
  Serial.println("📻 Verificando arquivos de áudio...");
  
  File root = SPIFFS.open("/");
  File file = root.openNextFile();
  int audioCount = 0;
  
  while (file) {
    String filename = file.name();
    if (filename.endsWith(".aud")) {
      Serial.printf("🎵 Áudio: %s (%d bytes)\n", filename.c_str(), file.size());
      audioCount++;
    }
    file = root.openNextFile();
  }
  
  Serial.printf("📻 Total de arquivos de áudio: %d\n", audioCount);
}

// ==================== FUNÇÕES DE AUTENTICAÇÃO ====================
String gerarTokenSessao() {
  String token = "";
  for(int i = 0; i < 32; i++) {
    token += String(random(16), HEX);
  }
  return token;
}

bool verificarLogin() {
  if (!security.webLogado) return false;
  if (millis() - security.tempoLogin > security.tempoExpiraLogin) {
    security.webLogado = false;
    security.sessionToken = "";
    return false;
  }
  return true;
}

bool verificarAutenticacao() {
  // Verifica se tem token nos headers
  if (server.hasHeader("Authorization")) {
    String token = server.header("Authorization");
    if (token == "Bearer " + security.sessionToken && verificarLogin()) {
      return true;
    }
  }
  
  // Verifica se tem token como parâmetro
  if (server.hasArg("token")) {
    String token = server.arg("token");
    if (token == security.sessionToken && verificarLogin()) {
      return true;
    }
  }
  
  return false;
}

// ==================== BUFFER DE EVENTOS ====================
void adicionarEventoAlarme(String tipo, int coifa, String detalhes, bool extincaoAtivada) {
  EventoAlarme evento;
  evento.timestamp = millis();
  evento.tipo = tipo;
  evento.coifa = coifa;
  evento.detalhes = detalhes;
  evento.extincaoAtivada = extincaoAtivada;
  evento.duracaoAlarme = 0;
  evento.enviado = false;
  
  buffer.alarmes[buffer.indexAlarme] = evento;
  buffer.indexAlarme = (buffer.indexAlarme + 1) % 10;
  if (buffer.totalAlarmes < 10) buffer.totalAlarmes++;
  
  Serial.println("📝 Evento Alarme: " + tipo + " Coifa:" + String(coifa));
}

void adicionarEventoGas(String tipo, String motivo, int horasExtras) {
  EventoGas evento;
  evento.timestamp = millis();
  evento.tipo = tipo;
  evento.motivo = motivo;
  evento.horasExtras = horasExtras;
  evento.enviado = false;
  
  buffer.gas[buffer.indexGas] = evento;
  buffer.indexGas = (buffer.indexGas + 1) % 20;
  if (buffer.totalGas < 20) buffer.totalGas++;
  
  Serial.println("📝 Evento Gas: " + tipo + " - " + motivo);
}

// ==================== SISTEMA E RESET ====================
void resetarSistema() {
  Serial.println("🔄 RESETANDO SISTEMA UPFIRE...");
  
  pararAudio();
  desligarTodosReles();
  
  // Liga exaustor novamente
  digitalWrite(PIN_EXAUSTOR_CTRL, HIGH);
  estado.exaustorDesligado = false;
  
  // Limpa estados
  estado.sistemaAtivo = false;
  estado.alarmeAtivo = false;
  estado.sireneAtiva = false;
  estado.audioAtivo = false;
  estado.contagem30s = false;
  estado.contagem10s = false;
  estado.coifaAcionada = 0;
  estado.tempoInicioAlarme = 0;
  estado.tempoPulsoDampers = 0;
  estado.dampersAbertos = false;
  
  // Volta para tela de status
  telaAtual = TELA_STATUS;
  
  // Registra reset no histórico
  adicionarEventoGas("SISTEMA_RESETADO", "MANUAL");
  
  Serial.println("✅ SISTEMA RESETADO - Exaustor religado");
  
  delay(1000);
  controlarValvulasGas();
}

void adicionarHoraGas() {
  if (estado.horasGasExtras < 12) {
    estado.horasGasExtras = 1; // Sempre 1 hora
    Serial.println("⏰ Adicionada 1 hora extra de gás");
    tocarAudio("gas_ativado");
    adicionarEventoGas("EXTRA_ADICIONADA", "MANUAL", 1);
  }
}

void resetarWiFi() {
  Serial.println("📶 RESETANDO WiFi...");
  config.wifiSSID = "";
  config.wifiPassword = "";
  salvarConfiguracoeExpandidas();
  
  // Registra reset WiFi
  adicionarEventoGas("WIFI_RESETADO", "MANUAL");
  
  delay(1000);
  ESP.restart();
}

// ==================== CONTROLE DE VÁLVULAS ====================
void controlarValvulasGas() {
  bool ligar = estado.gasLiberado && !estado.sistemaAtivo;
  
  if (config.numValvulasGas >= 1) digitalWrite(PIN_VALVULA_GAS1, ligar ? LOW : HIGH);
  if (config.numValvulasGas >= 2) digitalWrite(PIN_VALVULA_GAS2, ligar ? LOW : HIGH);
  if (config.numValvulasGas >= 3) digitalWrite(PIN_VALVULA_GAS3, ligar ? LOW : HIGH);
}

void fecharValvulasGas() {
  digitalWrite(PIN_VALVULA_GAS1, HIGH);
  digitalWrite(PIN_VALVULA_GAS2, HIGH);
  digitalWrite(PIN_VALVULA_GAS3, HIGH);
  estado.gasLiberado = false;
}

void ativarSaponificanteCoifa(int coifa) {
  switch (coifa) {
    case 1: 
      if (config.numSaponificantes >= 1) {
        digitalWrite(PIN_SAPONIF_COIFA1, LOW);
        Serial.println("🔥 Saponificante Coifa 1 ATIVADO");
      }
      break;
    case 2: 
      if (config.numSaponificantes >= 2) {
        digitalWrite(PIN_SAPONIF_COIFA2, LOW);
        Serial.println("🔥 Saponificante Coifa 2 ATIVADO");
      }
      break;
    case 3: 
      if (config.numSaponificantes >= 3) {
        digitalWrite(PIN_SAPONIF_COIFA3, LOW);
        Serial.println("🔥 Saponificante Coifa 3 ATIVADO");
      }
      break;
  }
}

void ativarSaponificantesConfigurados() {
  if (config.numSaponificantes >= 1) {
    digitalWrite(PIN_SAPONIF_COIFA1, LOW);
    Serial.println("🔥 Saponificante 1 ATIVADO");
  }
  if (config.numSaponificantes >= 2) {
    digitalWrite(PIN_SAPONIF_COIFA2, LOW);
    Serial.println("🔥 Saponificante 2 ATIVADO");
  }
  if (config.numSaponificantes >= 3) {
    digitalWrite(PIN_SAPONIF_COIFA3, LOW);
    Serial.println("🔥 Saponificante 3 ATIVADO");
  }
}

// ==================== SISTEMA DE MONITORAMENTO DE TESTES ====================
void atualizarStatusTeste(String equipamento, bool sucesso) {
  statusTestes.ultimoTeste = millis();
  statusTestes.totalTestes++;
  
  if (sucesso) {
    statusTestes.testesOK++;
  } else {
    statusTestes.testesFalha++;
  }
  
  // Atualiza status específico do equipamento
  if (equipamento == "VALVULA_1") statusTestes.valvula1OK = sucesso;
  else if (equipamento == "VALVULA_2") statusTestes.valvula2OK = sucesso;
  else if (equipamento == "VALVULA_3") statusTestes.valvula3OK = sucesso;
  else if (equipamento == "SAPONIFICANTE_1") statusTestes.saponif1OK = sucesso;
  else if (equipamento == "SAPONIFICANTE_2") statusTestes.saponif2OK = sucesso;
  else if (equipamento == "SAPONIFICANTE_3") statusTestes.saponif3OK = sucesso;
  else if (equipamento == "CO2") statusTestes.co2OK = sucesso;
  else if (equipamento == "SIRENE") statusTestes.sireneOK = sucesso;
  else if (equipamento == "DAMPERS") statusTestes.dampersOK = sucesso;
  else if (equipamento == "EXAUSTOR") statusTestes.exaustorOK = sucesso;
  else if (equipamento == "AUDIO") statusTestes.audioOK = sucesso;
  
  Serial.println("📊 Status teste " + equipamento + ": " + (sucesso ? "OK" : "FALHA"));
}
// ==================== LEITURA DE SENSORES ====================
void lerSensores() {
  // Estados das entradas
  estado.termostato1 = !digitalRead(PIN_TERMOSTATO_1);
  estado.termostato2 = !digitalRead(PIN_TERMOSTATO_2);
  estado.termostato3 = !digitalRead(PIN_TERMOSTATO_3);
  estado.botaoCoifa1 = !digitalRead(PIN_BOTAO_COIFA1);
  estado.botaoCoifa2 = !digitalRead(PIN_BOTAO_COIFA2);
  estado.botaoCoifa3 = !digitalRead(PIN_BOTAO_COIFA3);
  estado.feedbackExaustor = !digitalRead(PIN_EXAUSTORES_FB);
  
  // Feedback dos exaustores
  estado.exaustoresLigados = estado.feedbackExaustor;
  
  // Sensor de gás com ação imediata
  bool gasAnterior = estado.sensorGasAtivo;
  estado.sensorGasAtivo = !digitalRead(PIN_SENSOR_GAS);
  
  if (estado.sensorGasAtivo && !gasAnterior) {
    Serial.println("⚠️ GÁS DETECTADO!");
    tocarAudio("gas_detectado");
    
    // Liga sirene e fecha válvulas
    digitalWrite(PIN_SIRENE, HIGH);
    estado.sireneAtiva = true;
    fecharValvulasGas();
    Serial.println("🚨 Válvulas de gás FECHADAS por detecção de gás");
    
    // Registra evento
    adicionarEventoGas("SENSOR_GAS_ATIVO", "DETECCAO_AUTOMATICA");
  }
  
  // Libera gás apenas se todas condições OK
  estado.gasLiberado = estado.exaustoresLigados && 
                      !estado.sensorGasAtivo && 
                      !estado.sistemaAtivo &&
                      estado.gasHorarioAtivo;
  
  controlarValvulasGas();
}

// ==================== CONTROLE HORÁRIO DO GÁS COM HISTÓRICO ====================
void verificarHorarioGasComHistorico() {
  if (millis() - estado.ultimoCheckHorario < 20000) return;
  estado.ultimoCheckHorario = millis();
  
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) return;
  
  int horaAtual = timeinfo.tm_hour;
  bool dentroHorario = false;
  
  if (config.horaLigarGas <= config.horaDesligarGas) {
    dentroHorario = (horaAtual >= config.horaLigarGas && horaAtual < config.horaDesligarGas);
  } else {
    dentroHorario = (horaAtual >= config.horaLigarGas || horaAtual < config.horaDesligarGas);
  }
  
  if (!dentroHorario && estado.horasGasExtras > 0) {
    dentroHorario = true;
    static int ultimaHora = -1;
    if (ultimaHora != horaAtual && ultimaHora != -1) {
      estado.horasGasExtras--;
      adicionarEventoGas("HORA_EXTRA_CONSUMIDA", "AUTOMATICO");
      Serial.println("⏰ Hora extra consumida. Restam: " + String(estado.horasGasExtras));
    }
    ultimaHora = horaAtual;
  }
  
  bool gasAnterior = estado.gasHorarioAtivo;
  estado.gasHorarioAtivo = dentroHorario;
  
  if (gasAnterior != estado.gasHorarioAtivo) {
    if (estado.gasHorarioAtivo) {
      adicionarEventoGas("LIGADO", "HORARIO");
      tocarAudio("gas_ativado");
      Serial.println("⏰ Horário de gás ATIVADO");
    } else {
      adicionarEventoGas("DESLIGADO", "HORARIO");
      Serial.println("⏰ Horário de gás DESATIVADO");
    }
  }
}

// ==================== LÓGICA DE SEGURANÇA COM HISTÓRICO ====================
void processarLogicaSegurancaComHistorico() {
  bool fogoDetectado = false;
  int coifaComFogo = 0;
  
  // Verifica termostatos
  if (config.numCoifas >= 1 && estado.termostato1) { 
    fogoDetectado = true; 
    coifaComFogo = 1; 
  }
  if (config.numCoifas >= 2 && estado.termostato2) { 
    fogoDetectado = true; 
    coifaComFogo = 2; 
  }
  if (config.numCoifas >= 3 && estado.termostato3) { 
    fogoDetectado = true; 
    coifaComFogo = 3; 
  }
  
  // Inicia alarme COM HISTÓRICO
  if (!estado.alarmeAtivo) {
    if (fogoDetectado) {
      String evento = "FOGO DETECTADO COIFA " + String(coifaComFogo);
      iniciarAlarme(coifaComFogo, evento);
      adicionarEventoAlarme("TERMOSTATO", coifaComFogo, evento, false);
    } else if (estado.botaoCoifa1) {
      String evento = "BOTOEIRA COIFA 1 ACIONADA";
      iniciarAlarme(1, evento);
      adicionarEventoAlarme("BOTOEIRA", 1, evento, false);
    } else if (estado.botaoCoifa2) {
      String evento = "BOTOEIRA COIFA 2 ACIONADA";
      iniciarAlarme(2, evento); 
      adicionarEventoAlarme("BOTOEIRA", 2, evento, false);
    } else if (estado.botaoCoifa3) {
      String evento = "BOTOEIRA COIFA 3 ACIONADA";
      iniciarAlarme(3, evento);
      adicionarEventoAlarme("BOTOEIRA", 3, evento, false);
    } else if (estado.sensorGasAtivo) {
      String evento = "SENSOR DE GÁS ACIONADO";
      adicionarEventoAlarme("SENSOR_GAS", 0, evento, false);
    }
  }
  
  // Para extinção se condição cessar
  if (estado.alarmeAtivo && estado.sistemaAtivo) {
    bool condicaoMantem = false;
    
    if (estado.coifaAcionada == 1) condicaoMantem = estado.termostato1 || estado.botaoCoifa1;
    else if (estado.coifaAcionada == 2) condicaoMantem = estado.termostato2 || estado.botaoCoifa2;
    else if (estado.coifaAcionada == 3) condicaoMantem = estado.termostato3 || estado.botaoCoifa3;
    else if (estado.coifaAcionada == 0) condicaoMantem = estado.sensorGasAtivo;
    
    if (!condicaoMantem) {
      Serial.println("⚠️ CONDIÇÃO DE FOGO CESSOU - Parando CO2 e saponificantes");
      digitalWrite(PIN_CO2, HIGH);
      digitalWrite(PIN_SAPONIF_COIFA1, HIGH);
      digitalWrite(PIN_SAPONIF_COIFA2, HIGH);
      digitalWrite(PIN_SAPONIF_COIFA3, HIGH);
    }
  }
  
  // Processa sequência do alarme
  if (estado.alarmeAtivo) {
    processarSequenciaAlarme();
    telaAtual = TELA_ALARME;
  }
  
  // Controla pulso dos dampers
  if (estado.tempoPulsoDampers > 0 && millis() > estado.tempoPulsoDampers) {
    digitalWrite(PIN_DAMPERS, HIGH);
    estado.tempoPulsoDampers = 0;
    estado.dampersAbertos = false;
    Serial.println("Dampers fechados após pulso");
  }
}

void iniciarAlarme(int coifa, String evento) {
  Serial.println("🚨 ALARME INICIADO: " + evento);
  
  estado.alarmeAtivo = true;
  estado.coifaAcionada = coifa;
  estado.tempoInicioAlarme = millis();
  estado.sireneAtiva = true;
  
  // AÇÕES IMEDIATAS
  
  // 1. Desliga exaustor
  digitalWrite(PIN_EXAUSTOR_CTRL, LOW);
  estado.exaustorDesligado = true;
  Serial.println("🔥 Exaustor DESLIGADO");
  
  // 2. Fecha válvulas de gás
  fecharValvulasGas();
  Serial.println("🔥 Válvulas de gás FECHADAS");
  
  // 3. Liga sirene
  digitalWrite(PIN_SIRENE, HIGH);
  Serial.println("🔥 Sirene LIGADA PERMANENTE");
  
  // 4. Abre dampers
  digitalWrite(PIN_DAMPERS, LOW);
  estado.tempoPulsoDampers = millis() + (config.pulsoDampers * 1000);
  estado.dampersAbertos = true;
  Serial.println("🔥 Dampers ABERTOS por " + String(config.pulsoDampers) + "s");
  
  // 5. Ativa contatos secos
  if (config.contatosSecosAtivos) {
    digitalWrite(PIN_CONTATO_SECO1, HIGH);
    Serial.println("🔥 Contatos secos ATIVADOS");
  }
  
  // 6. Toca áudio
  tocarAudio("alarme_incendio");
}

void processarSequenciaAlarme() {
  unsigned long tempoDecorrido = millis() - estado.tempoInicioAlarme;
  unsigned long segundosRestantes = (config.delayAcionamento * 1000 - tempoDecorrido) / 1000;
  
  // Áudios de contagem
  if (!estado.contagem30s && segundosRestantes <= 30 && segundosRestantes > 25) {
    estado.contagem30s = true;
    tocarAudio("30_segundos");
    Serial.println("🔊 Áudio: 30 segundos");
  }
  
  if (!estado.contagem10s && segundosRestantes <= 10 && segundosRestantes > 5) {
    estado.contagem10s = true;
    tocarAudio("10_segundos");
    Serial.println("🔊 Áudio: 10 segundos");
  }
  
  // Mantém sirene ligada
  if (estado.sireneAtiva && !digitalRead(PIN_SIRENE)) {
    digitalWrite(PIN_SIRENE, HIGH);
  }
  
  // Ativa extinção após delay
  if (tempoDecorrido >= (config.delayAcionamento * 1000) && !estado.sistemaAtivo) {
    estado.sistemaAtivo = true;
    
    Serial.println("🔥 ATIVANDO SISTEMA DE EXTINÇÃO!");
    
    // CO2
    digitalWrite(PIN_CO2, LOW);
    Serial.println("🔥 CO2 ATIVADO");
    
    // Saponificantes
    if (config.modoCoifasSeparadas && estado.coifaAcionada > 0) {
      ativarSaponificanteCoifa(estado.coifaAcionada);
    } else {
      ativarSaponificantesConfigurados();
    }
    
    // Registra extinção no histórico
    if (estado.coifaAcionada > 0) {
      adicionarEventoAlarme("EXTINCAO_ATIVADA", estado.coifaAcionada, "CO2 e Saponificantes ativados", true);
    }
    
    tocarAudio("alarme_incendio");
  }
}

// ==================== INTERFACE TOUCH ====================
void processarBotoesTouch() {
  // Configurações de sensibilidade e debounce
  const int TOUCH_THRESHOLD = 40;           // Ajuste conforme necessário (30-60)
  const unsigned long DEBOUNCE_DELAY = 1000; // Debounce de 1000ms
  static unsigned long ultimoTouchMenu = 0;
  static unsigned long ultimoTouchConfig = 0;
  
  unsigned long agora = millis();
  
  // Leituras dos sensores touch com filtro
  int valorMenu = touchRead(PIN_TOUCH_MENU);
  int valorConfig = touchRead(PIN_TOUCH_CONFIG);
  
  bool menuPressed = (valorMenu < TOUCH_THRESHOLD);
  bool configPressed = (valorConfig < TOUCH_THRESHOLD);
  
  // Debug touch (descomente para calibrar)
  // Serial.println("Touch MENU: " + String(valorMenu) + " | Touch CONFIG: " + String(valorConfig));
  
  // ==================== BOTÃO MENU (Navegação) ====================
  // Aplicar debounce no botão MENU
  if (menuPressed && (agora - ultimoTouchMenu) < DEBOUNCE_DELAY) {
    return; // Ignora leituras muito próximas
  }
  
  if (menuPressed && !touchMenuPressed) {
    touchMenuPressed = true;
    tempoTouchMenu = agora;
    ultimoTouchMenu = agora;
    
  } else if (menuPressed && touchMenuPressed) {
    unsigned long tempoSeguro = agora - tempoTouchMenu;
    
    // Segurou por 30 segundos = Reset WiFi
    if (tempoSeguro > 30000 && !estado.alarmeAtivo) {
      Serial.println("🔄 Reset WiFi ativado por touch longo");
      tocarAudio("gas_detectado"); // Som de aviso
      resetarWiFi();
      touchMenuPressed = false;
      ultimoTouchMenu = agora;
    }
    
  } else if (!menuPressed && touchMenuPressed) {
    unsigned long tempoSeguro = agora - tempoTouchMenu;
    touchMenuPressed = false;
    ultimoTouchMenu = agora;
    
    // Toque válido: entre 500ms e 2000ms, sem alarme ativo
    if (!estado.alarmeAtivo && tempoSeguro >= 500 && tempoSeguro < 2000) {
      trocarTela();
      Serial.println("📱 Touch MENU: Tela alterada");
    }
  }
  
  // ==================== BOTÃO CONFIG (Ações) ====================
  // Aplicar debounce no botão CONFIG
  if (configPressed && (agora - ultimoTouchConfig) < DEBOUNCE_DELAY) {
    return; // Ignora leituras muito próximas
  }
  
  if (configPressed && !touchConfigPressed) {
    touchConfigPressed = true;
    tempoTouchConfig = agora;
    ultimoTouchConfig = agora;
    
  } else if (configPressed && touchConfigPressed) {
    unsigned long tempoSeguro = agora - tempoTouchConfig;
    
    // Segurou por 10 segundos na tela GAS_TEMPO = +1 hora
    if (tempoSeguro > 10000 && telaAtual == TELA_GAS_TEMPO && !estado.alarmeAtivo) {
      Serial.println("⏰ Hora extra ativada por touch longo");
      adicionarHoraGas();
      touchConfigPressed = false;
      ultimoTouchConfig = agora;
    }
    
    // Segurou por 15 segundos = Modo técnico/debug
    if (tempoSeguro > 15000 && !estado.alarmeAtivo) {
      Serial.println("🔧 Modo técnico ativado");
      debugFirebase();
      tocarAudio("alarme_incendio");
      touchConfigPressed = false;
      ultimoTouchConfig = agora;
    }
    
  } else if (!configPressed && touchConfigPressed) {
    unsigned long tempoSeguro = agora - tempoTouchConfig;
    touchConfigPressed = false;
    ultimoTouchConfig = agora;
    
    // Toque válido: entre 500ms e 2000ms, com alarme ativo = RESET
    if (tempoSeguro >= 500 && tempoSeguro < 2000 && estado.alarmeAtivo) {
      Serial.println("🚨 Reset sistema ativado por touch durante alarme");
      resetarSistema();
    }
    // Toque válido sem alarme = ação específica da tela
    else if (tempoSeguro >= 500 && tempoSeguro < 2000 && !estado.alarmeAtivo) {
      executarAcaoTela();
    }
  }
}

void trocarTela() {
  // Pula tela de alarme se não estiver em alarme
  do {
    telaAtual = (TelaAtual)((telaAtual + 1) % TELA_TOTAL);
  } while (telaAtual == TELA_ALARME && !estado.alarmeAtivo);
  
  ultimaTrocaTela = millis();
  Serial.println("📺 Tela: " + String(telaAtual) + " - " + obterNomeTela());
}

String obterNomeTela() {
  switch (telaAtual) {
    case TELA_STATUS: return "STATUS";
    case TELA_HORARIO: return "HORÁRIO";
    case TELA_WIFI: return "WiFi";
    case TELA_GAS_TEMPO: return "GÁS/TEMPO";
    case TELA_CONFIG: return "CONFIG";
    case TELA_MANUTENCAO: return "MANUTENÇÃO";
    case TELA_ALARME: return "ALARME";
    default: return "DESCONHECIDA";
  }
}

void executarAcaoTela() {
  switch (telaAtual) {
    case TELA_STATUS:
      // Força atualização do status
      Serial.println("📊 Atualizando status...");
      lerSensores();
      break;
      
    case TELA_WIFI:
      // Tenta reconectar WiFi
      if (!estado.wifiConectado) {
        Serial.println("📶 Tentando reconectar WiFi...");
        tentarConexaoWiFi();
      }
      break;
      
    case TELA_GAS_TEMPO:
      // Força verificação do horário
      Serial.println("⏰ Verificando horário do gás...");
      verificarHorarioGasComHistorico();
      break;
      
    case TELA_CONFIG:
      // Salva configurações atuais
      Serial.println("💾 Salvando configurações...");
      salvarConfiguracoeExpandidas();
      tocarAudio("gas_ativado");
      break;
      
    case TELA_MANUTENCAO:
      // Testa sirene
      Serial.println("🔧 Teste rápido - Sirene");
      testeSirene();
      break;
      
    default:
      Serial.println("📱 Ação não definida para esta tela");
      break;
  }
}
// ==================== FIREBASE AUTHENTICATION CORRIGIDO ====================
bool obterTokenFirebase() {
  if (firebase.authToken != "" && millis() < firebase.tokenExpires) {
    return true; // Token ainda válido
  }
  
  if (firebase.tentandoConectar) return false;
  
  // Controla tentativas
  if (firebase.tentativasConexao >= firebase.maxTentativas) {
    if (millis() - firebase.ultimaTentativa < 300000) { // 5min de cooldown
      return false;
    }
    firebase.tentativasConexao = 0;
  }
  
  firebase.tentandoConectar = true;
  firebase.ultimaTentativa = millis();
  firebase.tentativasConexao++;
  
  Serial.println("🔥 Tentativa Firebase: " + String(firebase.tentativasConexao));
  
  WiFiClientSecure client;
  client.setInsecure(); // Para testes - em produção use certificados
  
  HTTPClient http;
  
  // URL corrigida para autenticação
  String url = "https://identitytoolkit.googleapis.com/v1/accounts:signUp?key=" + firebase.apiKey;
  
  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(firebase.timeoutTentativa);
  
  String payload = "{\"returnSecureToken\":true}";
  
  Serial.println("🔥 Fazendo requisição Firebase...");
  int httpCode = http.POST(payload);
  
  firebase.tentandoConectar = false;
  
  if (httpCode == 200) {
    String response = http.getString();
    Serial.println("🔥 Resposta Firebase: " + response.substring(0, 100) + "...");
    
    StaticJsonDocument<1024> doc;
    DeserializationError error = deserializeJson(doc, response);
    
    if (!error) {
      firebase.authToken = doc["idToken"].as<String>();
      firebase.refreshToken = doc["refreshToken"].as<String>();
      
      // Token válido por 1 hora, renovamos aos 50 min
      firebase.tokenExpires = millis() + (50 * 60 * 1000);
      firebase.conectado = true;
      firebase.tentativasConexao = 0;
      
      Serial.println("✅ Token Firebase obtido com sucesso!");
      Serial.println("🔥 Token: " + firebase.authToken.substring(0, 30) + "...");
      
      http.end();
      return true;
    } else {
      Serial.println("❌ Erro parsing JSON: " + String(error.c_str()));
    }
  } else if (httpCode == 400) {
    // Erro 400 pode indicar que precisa de uma abordagem diferente
    Serial.println("❌ Erro 400 - Tentando método alternativo...");
    http.end();
    return tentarMetodoAlternativo();
  } else {
    Serial.println("❌ Erro HTTP Firebase: " + String(httpCode));
    if (httpCode > 0) {
      String errorResponse = http.getString();
      Serial.println("❌ Resposta erro: " + errorResponse.substring(0, 200));
    }
  }
  
  http.end();
  firebase.conectado = false;
  return false;
}

// ==================== MÉTODO ALTERNATIVO SEM AUTENTICAÇÃO ====================
bool tentarMetodoAlternativo() {
  Serial.println("🔥 Tentando método alternativo (sem auth)...");
  
  // Para teste, vamos tentar enviar dados diretamente sem autenticação
  StaticJsonDocument<256> doc;
  doc["teste"] = true;
  doc["timestamp"] = millis();
  doc["central"] = centralID.id;
  doc["status"] = "TESTE_SEM_AUTH";
  doc["ip"] = WiFi.localIP().toString();
  
  String dados;
  serializeJson(doc, dados);
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  String url = firebase.databaseURL + "/teste_conexao/" + centralID.id + ".json";
  
  Serial.println("🔥 Testando URL sem auth: " + url);
  
  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(15000);
  
  int httpCode = http.PUT(dados);
  
  if (httpCode == 200) {
    String response = http.getString();
    Serial.println("✅ Sucesso sem autenticação! Resposta: " + response);
    
    // Define como "conectado" para usar método sem auth
    firebase.conectado = true;
    firebase.authToken = "SEM_AUTH";
    firebase.tokenExpires = millis() + (24 * 60 * 60 * 1000); // 24h
    
    http.end();
    return true;
  } else {
    Serial.println("❌ Falha no método alternativo: " + String(httpCode));
    if (httpCode > 0) {
      String errorResponse = http.getString();
      Serial.println("❌ Resposta: " + errorResponse.substring(0, 200));
    }
  }
  
  http.end();
  return false;
}

// ==================== ENVIO DADOS FIREBASE ADAPTADO ====================
bool enviarDadosFirebase(String caminho, String dados) {
  if (!estado.wifiConectado) {
    Serial.println("❌ WiFi desconectado - não enviando");
    return false;
  }
  
  if (!firebase.conectado) {
    Serial.println("❌ Firebase desconectado");
    return false;
  }
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  String url;
  
  // Se estamos usando método sem auth, não adiciona token
  if (firebase.authToken == "SEM_AUTH") {
    url = firebase.databaseURL + "/" + caminho + ".json";
  } else {
    url = firebase.databaseURL + "/" + caminho + ".json?auth=" + firebase.authToken;
  }
  
  http.begin(client, url);
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(15000);
  
  int httpCode = http.PUT(dados);
  
  if (httpCode == 200) {
    String response = http.getString();
    Serial.println("✅ Dados enviados: " + caminho);
    http.end();
    return true;
  } else {
    Serial.println("❌ Erro envio " + caminho + ": " + String(httpCode));
    if (httpCode > 0) {
      String errorResponse = http.getString();
      Serial.println("❌ Erro resposta: " + errorResponse.substring(0, 100));
    }
    
    // Se erro de autenticação, limpa token
    if (httpCode == 401 || httpCode == 403) {
      firebase.authToken = "";
      firebase.conectado = false;
    }
  }
  
  http.end();
  return false;
}

// ==================== IDENTIFICAÇÃO DA CENTRAL ====================
void gerarIdentificacaoCentral() {
  uint64_t chipid = ESP.getEfuseMac();
  centralID.chipId = String((uint32_t)(chipid >> 32), HEX) + String((uint32_t)chipid, HEX);
  centralID.macAddress = WiFi.macAddress();
  
  // ID único baseado no MAC
  centralID.id = "UPFIRE_" + centralID.macAddress;
  centralID.id.replace(":", "");
  
  // Carrega dados salvos se existirem
  centralID.cliente = preferences.getString("cliente", "CLIENTE_NAO_DEFINIDO");
  centralID.local = preferences.getString("local", "LOCAL_NAO_DEFINIDO");
  centralID.timestampInstalacao = preferences.getULong("instalacao", 0);
  centralID.registrada = preferences.getBool("registrada", false);
  
  Serial.println("🆔 ID Central: " + centralID.id);
  Serial.println("🏪 Cliente: " + centralID.cliente);
  Serial.println("📍 Local: " + centralID.local);
  Serial.println("🏢 Estabelecimento: " + centralID.nomeEstabelecimento);
}

// ==================== PING/HEARTBEAT FIREBASE ====================
bool enviarPingFirebase() {
  StaticJsonDocument<256> doc;
  doc["timestamp"] = millis();
  doc["status"] = "ONLINE";
  doc["ip"] = WiFi.localIP().toString();
  doc["rssi"] = WiFi.RSSI();
  doc["heap"] = ESP.getFreeHeap();
  doc["alarmeAtivo"] = estado.alarmeAtivo;
  doc["gasLiberado"] = estado.gasLiberado;
  doc["exaustorOK"] = !estado.exaustorDesligado;
  
  String dados;
  serializeJson(doc, dados);
  
  return enviarDadosFirebase("heartbeat/" + centralID.id, dados);
}

// ==================== REGISTRO COMPLETO DA CENTRAL ====================
bool registrarCentralCompleta() {
  if (centralID.registrada && firebase.conectado) {
    return true;
  }
  
  Serial.println("🔥 Registrando central completa no Firebase...");
  
  StaticJsonDocument<1024> doc;
  
  // Informações básicas
  doc["id"] = centralID.id;
  doc["nomeEstabelecimento"] = centralID.nomeEstabelecimento;
  doc["cliente"] = centralID.cliente;
  doc["local"] = centralID.local;
  doc["macAddress"] = centralID.macAddress;
  doc["chipId"] = centralID.chipId;
  doc["versaoFirmware"] = centralID.versaoFirmware;
  doc["ip"] = WiFi.localIP().toString();
  
  // DADOS PARA SINCRONIZAÇÃO COM APPS
  JsonObject dadosCliente = doc.createNestedObject("dadosCliente");
  dadosCliente["nomeLogin"] = centralID.nomeEstabelecimento;
  dadosCliente["senhaCliente"] = centralID.senhaCliente; // SENHA SALVA NO FIREBASE
  dadosCliente["ativo"] = centralID.nomeConfigurado;
  dadosCliente["ultimoLogin"] = 0;
  dadosCliente["appPermissions"] = "status,historico,notificacoes";
  
  // Configurações de administração
  JsonObject configAdmin = doc.createNestedObject("administracao");
  configAdmin["controleRemoto"] = admin.permitirControleRemoto;
  configAdmin["otaHabilitado"] = ota.otaHabilitado;
  configAdmin["autoUpdate"] = ota.autoUpdate;
  configAdmin["ultimoComando"] = admin.ultimoComandoExecutado;
  
  // Timestamps
  doc["timestampRegistro"] = millis();
  doc["timestampInstalacao"] = centralID.timestampInstalacao;
  doc["ultimaConexao"] = millis();
  doc["ultimaVerificacaoOTA"] = ota.ultimaVerificacao;
  
  // Status atual
  doc["status"] = "ONLINE";
  doc["alarmeAtivo"] = estado.alarmeAtivo;
  doc["sistemaAtivo"] = estado.sistemaAtivo;
  doc["versaoAtual"] = centralID.versaoFirmware;
  
  // Configurações técnicas
  JsonObject config_obj = doc.createNestedObject("configuracao");
  config_obj["numCoifas"] = config.numCoifas;
  config_obj["numSaponificantes"] = config.numSaponificantes;
  config_obj["numValvulasGas"] = config.numValvulasGas;
  config_obj["delayAcionamento"] = config.delayAcionamento;
  config_obj["horaLigarGas"] = config.horaLigarGas;
  config_obj["horaDesligarGas"] = config.horaDesligarGas;
  config_obj["audioHabilitado"] = config.audioHabilitado;
  
  // Estados em tempo real
  JsonObject estado_obj = doc.createNestedObject("estadoAtual");
  estado_obj["gasLiberado"] = estado.gasLiberado;
  estado_obj["gasHorarioAtivo"] = estado.gasHorarioAtivo;
  estado_obj["exaustorDesligado"] = estado.exaustorDesligado;
  estado_obj["sensorGasAtivo"] = estado.sensorGasAtivo;
  estado_obj["horasGasExtras"] = estado.horasGasExtras;
  
  String dados;
  serializeJson(doc, dados);
  
  bool sucesso = enviarDadosFirebase("centrais/" + centralID.id, dados);
  
  if (sucesso) {
    centralID.registrada = true;
    salvarDadosCentral();
    Serial.println("✅ Central completa registrada no Firebase!");
    Serial.println("🔐 Senha cliente sincronizada: " + centralID.senhaCliente);
    return true;
  } else {
    Serial.println("❌ Falha ao registrar central completa");
    return false;
  }
}

// ==================== ENVIO STATUS TEMPO REAL ====================
bool enviarStatusTempoReal() {
  if (millis() - firebase.ultimoEnvio < firebase.intervalEnvio) {
    return true;
  }
  
  StaticJsonDocument<1024> doc;
  
  // Timestamp e uptime
  doc["timestamp"] = millis();
  doc["uptime"] = millis() / 1000;
  
  // Informações de conexão
  doc["wifi"]["ssid"] = config.wifiSSID;
  doc["wifi"]["ip"] = WiFi.localIP().toString();
  doc["wifi"]["rssi"] = WiFi.RSSI();
  doc["sistema"]["heap"] = ESP.getFreeHeap();
  doc["sistema"]["versao"] = centralID.versaoFirmware;
  
  // Estados principais do sistema
  JsonObject sistema = doc.createNestedObject("estado");
  sistema["alarmeAtivo"] = estado.alarmeAtivo;
  sistema["sistemaAtivo"] = estado.sistemaAtivo;
  sistema["gasLiberado"] = estado.gasLiberado;
  sistema["gasHorarioAtivo"] = estado.gasHorarioAtivo;
  sistema["horasGasExtras"] = estado.horasGasExtras;
  sistema["exaustorDesligado"] = estado.exaustorDesligado;
  sistema["sensorGasAtivo"] = estado.sensorGasAtivo;
  sistema["coifaAcionada"] = estado.coifaAcionada;
  sistema["dampersAbertos"] = estado.dampersAbertos;
  sistema["sireneAtiva"] = estado.sireneAtiva;
  sistema["audioAtivo"] = estado.audioAtivo;
  
  // Estados das entradas (sensores)
  JsonObject sensores = doc.createNestedObject("sensores");
  sensores["termostato1"] = estado.termostato1;
  sensores["termostato2"] = estado.termostato2;
  sensores["termostato3"] = estado.termostato3;
  sensores["botaoCoifa1"] = estado.botaoCoifa1;
  sensores["botaoCoifa2"] = estado.botaoCoifa2;
  sensores["botaoCoifa3"] = estado.botaoCoifa3;
  sensores["feedbackExaustor"] = estado.feedbackExaustor;
  sensores["sensorGas"] = estado.sensorGasAtivo;
  
  String dados;
  serializeJson(doc, dados);
  
  bool sucesso = enviarDadosFirebase("status/" + centralID.id, dados);
  
  if (sucesso) {
    firebase.ultimoEnvio = millis();
    return true;
  }
  
  return false;
}

// ==================== ENVIO DE EVENTOS HISTÓRICO ====================
bool enviarEventosHistorico() {
  bool todosSucesso = true;
  int eventosEnviados = 0;
  
  // Envia alarmes pendentes
  for (int i = 0; i < buffer.totalAlarmes; i++) {
    EventoAlarme& evento = buffer.alarmes[i];
    if (evento.enviado) continue;
    
    StaticJsonDocument<512> doc;
    doc["timestamp"] = evento.timestamp;
    doc["tipo"] = evento.tipo;
    doc["coifa"] = evento.coifa;
    doc["detalhes"] = evento.detalhes;
    doc["extincaoAtivada"] = evento.extincaoAtivada;
    doc["duracaoAlarme"] = evento.duracaoAlarme;
    doc["centralId"] = centralID.id;
    doc["cliente"] = centralID.cliente;
    doc["local"] = centralID.local;
    doc["nomeEstabelecimento"] = centralID.nomeEstabelecimento;
    
    String dados;
    serializeJson(doc, dados);
    
    String caminhoAlarme = "historico/alarmes/" + String(evento.timestamp) + "_" + centralID.id;
    if (enviarDadosFirebase(caminhoAlarme, dados)) {
      evento.enviado = true;
      eventosEnviados++;
    } else {
      todosSucesso = false;
      break; // Para na primeira falha
    }
  }
  
  // Envia eventos de gás pendentes
  for (int i = 0; i < buffer.totalGas; i++) {
    EventoGas& evento = buffer.gas[i];
    if (evento.enviado) continue;
    
    StaticJsonDocument<384> doc;
    doc["timestamp"] = evento.timestamp;
    doc["tipo"] = evento.tipo;
    doc["motivo"] = evento.motivo;
    doc["horasExtras"] = evento.horasExtras;
    doc["centralId"] = centralID.id;
    doc["cliente"] = centralID.cliente;
    doc["local"] = centralID.local;
    doc["nomeEstabelecimento"] = centralID.nomeEstabelecimento;
    
    String dados;
    serializeJson(doc, dados);
    
    String caminhoGas = "historico/gas/" + String(evento.timestamp) + "_" + centralID.id;
    if (enviarDadosFirebase(caminhoGas, dados)) {
      evento.enviado = true;
      eventosEnviados++;
    } else {
      todosSucesso = false;
      break;
    }
  }
  
  if (eventosEnviados > 0) {
    Serial.println("📤 " + String(eventosEnviados) + " eventos enviados ao Firebase");
  }
  
  return todosSucesso;
}

// ==================== LOOP PRINCIPAL FIREBASE EXPANDIDO ====================
void loopFirebaseExpandido() {
  if (!estado.wifiConectado) return;
  
  static unsigned long ultimoProcessamento = 0;
  unsigned long agora = millis();
  
  // Processa a cada 3 segundos para melhor responsividade
  if (agora - ultimoProcessamento < 3000) return;
  ultimoProcessamento = agora;
  
  // 1. Tenta conectar se necessário
  if (!firebase.conectado) {
    obterTokenFirebase();
    return;
  }
  
  // 2. Registra central se necessário
  if (!centralID.registrada) {
    registrarCentralCompleta();
    return;
  }
  
  // 3. Verifica comandos remotos
  verificarComandosRemotos();
  
  // 4. Ping/heartbeat a cada minuto
  if (agora - firebase.ultimoPing > firebase.intervalPing) {
    if (enviarPingFirebase()) {
      firebase.ultimoPing = agora;
    }
  }
  
  // 5. Status tempo real
  enviarStatusTempoReal();
  
  // 6. Verifica updates OTA
  verificarUpdateOTA();
  
  // 7. Eventos históricos (menos frequente)
  if (agora - firebase.ultimoSync > firebase.intervalSync) {
    if (enviarEventosHistorico()) {
      firebase.ultimoSync = agora;
    }
  }
}

// ==================== INICIALIZAÇÃO FIREBASE ====================
void inicializarFirebase() {
  Serial.println("🔥 Inicializando Firebase...");
  
  // Gera identificação da central
  gerarIdentificacaoCentral();
  
  // Limpa tokens antigos
  firebase.authToken = "";
  firebase.conectado = false;
  firebase.tentativasConexao = 0;
  
  if (estado.wifiConectado) {
    Serial.println("🔥 WiFi conectado, tentando Firebase...");
    
    // Tenta obter token imediatamente
    if (obterTokenFirebase()) {
      // Registra central
      registrarCentralCompleta();
      Serial.println("✅ Firebase inicializado com sucesso!");
    } else {
      Serial.println("⚠️ Firebase será tentado no loop principal");
    }
  } else {
    Serial.println("❌ WiFi desconectado - Firebase aguardando");
  }
}

// ==================== FUNÇÕES DE DEBUG ====================
void debugFirebase() {
  Serial.println("\n=== DEBUG FIREBASE ===");
  Serial.println("WiFi conectado: " + String(estado.wifiConectado ? "SIM" : "NÃO"));
  Serial.println("Firebase conectado: " + String(firebase.conectado ? "SIM" : "NÃO"));
  Serial.println("Central registrada: " + String(centralID.registrada ? "SIM" : "NÃO"));
  Serial.println("Token válido até: " + String((firebase.tokenExpires - millis()) / 1000) + "s");
  Serial.println("Tentativas: " + String(firebase.tentativasConexao));
  Serial.println("Último envio: " + String((millis() - firebase.ultimoEnvio) / 1000) + "s atrás");
  Serial.println("Último sync: " + String((millis() - firebase.ultimoSync) / 1000) + "s atrás");
  Serial.println("Central ID: " + centralID.id);
  Serial.println("Estabelecimento: " + centralID.nomeEstabelecimento);
  Serial.println("Controle remoto: " + String(admin.permitirControleRemoto ? "SIM" : "NÃO"));
  Serial.println("OTA habilitado: " + String(ota.otaHabilitado ? "SIM" : "NÃO"));
  Serial.println("Database URL: " + firebase.databaseURL);
  Serial.println("======================\n");
}
// ==================== VERIFICAÇÃO DE COMANDOS REMOTOS ====================
void verificarComandosRemotos() {
  if (!firebase.conectado) return;
  if (millis() - admin.ultimaVerificacaoComandos < admin.intervalComandos) return;
  if (!admin.permitirControleRemoto) return;
  
  admin.ultimaVerificacaoComandos = millis();
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  String url = firebase.databaseURL + "/comandos/" + centralID.id + ".json";
  if (firebase.authToken != "SEM_AUTH") {
    url += "?auth=" + firebase.authToken;
  }
  
  http.begin(client, url);
  http.setTimeout(10000);
  
  int httpCode = http.GET();
  
  if (httpCode == 200) {
    String response = http.getString();
    
    if (response != "null" && response.length() > 10) {
      Serial.println("📱 Comando remoto recebido: " + response.substring(0, 100));
      
      StaticJsonDocument<512> doc;
      deserializeJson(doc, response);
      
      String comando = doc["comando"];
      String parametros = doc["parametros"];
      unsigned long timestamp = doc["timestamp"];
      bool executado = doc["executado"] | false;
      
      // Só executa se não foi executado ainda
      if (!executado && timestamp > admin.timestampComando) {
        admin.comandoPendente = true;
        admin.tipoComando = comando;
        admin.parametros = parametros;
        admin.timestampComando = timestamp;
        admin.resultadoEnviado = false;
        
        executarComandoRemoto(comando, parametros);
      }
    }
  }
  
  http.end();
}

// ==================== EXECUÇÃO DE COMANDOS REMOTOS ====================
void executarComandoRemoto(String comando, String parametros) {
  Serial.println("🎮 Executando comando remoto: " + comando + " | Params: " + parametros);
  
  String resultado = "ERRO_COMANDO_DESCONHECIDO";
  bool sucesso = false;
  
  if (comando == "STATUS") {
    resultado = "Sistema: " + String(estado.alarmeAtivo ? "ALARME" : "NORMAL");
    resultado += " | Gas: " + String(estado.gasLiberado ? "ON" : "OFF");
    resultado += " | Exaustor: " + String(estado.exaustorDesligado ? "OFF" : "ON");
    sucesso = true;
    
  } else if (comando == "RESET_SISTEMA") {
    if (!estado.alarmeAtivo) {
      resetarSistema();
      resultado = "Sistema resetado com sucesso";
      sucesso = true;
    } else {
      resultado = "ERRO: Sistema em alarme";
    }
    
  } else if (comando == "ADICIONAR_HORA_GAS") {
    adicionarHoraGas();
    resultado = "Hora extra adicionada. Total: " + String(estado.horasGasExtras) + "h";
    sucesso = true;
    
  } else if (comando == "TESTE_SIRENE") {
    if (!estado.alarmeAtivo) {
      testeSirene();
      resultado = "Teste de sirene executado";
      sucesso = true;
    } else {
      resultado = "ERRO: Sistema em alarme";
    }
    
  } else if (comando == "TESTE_AUDIO") {
    if (!estado.alarmeAtivo) {
      String arquivo = parametros != "" ? parametros : "alarme_incendio";
      tocarAudio(arquivo);
      resultado = "Audio " + arquivo + " executado";
      sucesso = true;
    } else {
      resultado = "ERRO: Sistema em alarme";
    }
    
  } else if (comando == "CONFIGURAR_HORARIO_GAS") {
    StaticJsonDocument<128> params;
    deserializeJson(params, parametros);
    
    int horaInicio = params["inicio"] | config.horaLigarGas;
    int horaFim = params["fim"] | config.horaDesligarGas;
    
    if (horaInicio >= 0 && horaInicio <= 23 && horaFim >= 0 && horaFim <= 23) {
      config.horaLigarGas = horaInicio;
      config.horaDesligarGas = horaFim;
      salvarConfiguracoeExpandidas();
      resultado = "Horário configurado: " + String(horaInicio) + ":00 - " + String(horaFim) + ":00";
      sucesso = true;
    } else {
      resultado = "ERRO: Horários inválidos";
    }
    
  } else if (comando == "ATUALIZAR_FIRMWARE") {
    if (!estado.alarmeAtivo) {
      verificarUpdateOTA();
      if (ota.updateDisponivel) {
        executarOTA();
        resultado = "Update iniciado para versão " + ota.versaoDisponivel;
        sucesso = true;
      } else {
        resultado = "Nenhum update disponível";
        sucesso = true;
      }
    } else {
      resultado = "ERRO: Sistema em alarme";
    }
    
  } else if (comando == "REINICIAR_ESP") {
    resultado = "ESP32 reiniciando...";
    sucesso = true;
    enviarResultadoComando(resultado, sucesso);
    delay(1000);
    ESP.restart();
  }
  
  admin.resultadoComando = resultado;
  admin.ultimoComandoExecutado = comando;
  enviarResultadoComando(resultado, sucesso);
}

// ==================== ENVIO DE RESULTADO DO COMANDO ====================
void enviarResultadoComando(String resultado, bool sucesso) {
  StaticJsonDocument<256> doc;
  doc["resultado"] = resultado;
  doc["sucesso"] = sucesso;
  doc["timestamp"] = millis();
  doc["executado"] = true;
  doc["centralId"] = centralID.id;
  doc["comando"] = admin.tipoComando;
  
  String dados;
  serializeJson(doc, dados);
  
  bool enviado = enviarDadosFirebase("comandos/" + centralID.id + "/resultado", dados);
  
  if (enviado) {
    Serial.println("📤 Resultado enviado: " + resultado);
    
    // Limpa o comando original
    enviarDadosFirebase("comandos/" + centralID.id, "null");
    admin.comandoPendente = false;
    admin.resultadoEnviado = true;
  }
}

// ==================== SISTEMA OTA AVANÇADO ====================
void verificarUpdateOTA() {
  if (millis() - ota.ultimaVerificacao < ota.intervalVerificacao) return;
  if (!ota.otaHabilitado) return;
  
  ota.ultimaVerificacao = millis();
  
  Serial.println("🔄 Verificando updates OTA...");
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  String url = firebase.databaseURL + "/ota/central-upfire/latest.json";
  if (firebase.authToken != "SEM_AUTH") {
    url += "?auth=" + firebase.authToken;
  }
  
  http.begin(client, url);
  http.setTimeout(15000);
  
  int httpCode = http.GET();
  
  if (httpCode == 200) {
    String response = http.getString();
    Serial.println("📦 Resposta OTA: " + response);
    
    StaticJsonDocument<512> doc;
    deserializeJson(doc, response);
    
    String versaoRemota = doc["versao"];
    String urlBinario = doc["urlBinario"];
    String changelog = doc["changelog"];
    bool obrigatorio = doc["obrigatorio"] | false;
    bool ativo = doc["ativo"] | true;
    
    if (ativo && versaoRemota != "" && versaoRemota != centralID.versaoFirmware) {
      ota.versaoDisponivel = versaoRemota;
      ota.urlBinario = urlBinario;
      ota.changelogUpdate = changelog;
      ota.updateDisponivel = true;
      ota.updateObrigatorio = obrigatorio;
      
      Serial.println("🆕 Update disponível: " + versaoRemota);
      Serial.println("📋 Changelog: " + changelog);
      
      // Registra no Firebase
      registrarUpdateDisponivel();
      
      // Auto-update se habilitado ou obrigatório
      if (ota.autoUpdate || obrigatorio) {
        if (!estado.alarmeAtivo) {
          Serial.println("🔄 Iniciando auto-update...");
          executarOTA();
        } else {
          Serial.println("⚠️ Update adiado - sistema em alarme");
        }
      }
    } else {
      ota.updateDisponivel = false;
      if (ativo) {
        Serial.println("✅ Firmware atualizado");
      } else {
        Serial.println("⚠️ Updates OTA desabilitados no servidor");
      }
    }
  } else {
    Serial.println("❌ Erro verificação OTA: " + String(httpCode));
  }
  
  http.end();
}

bool executarOTA() {
  if (!ota.updateDisponivel || ota.updateEmAndamento) return false;
  if (estado.alarmeAtivo) {
    Serial.println("❌ OTA cancelado - sistema em alarme");
    return false;
  }
  
  Serial.println("🔄 Iniciando OTA: " + ota.versaoDisponivel);
  ota.updateEmAndamento = true;
  ota.progressoUpdate = 0;
  ota.statusUpdate = "Iniciando download...";
  ota.timestampUpdate = millis();
  
  // Notifica início do update
  registrarInicioUpdate();
  
  // Para sistema durante update
  pararAudio();
  desligarTodosReles();
  
  // Mantém exaustor ligado durante update (segurança)
  digitalWrite(PIN_EXAUSTOR_CTRL, HIGH);
  
  WiFiClientSecure client;
  client.setInsecure();
  
  HTTPClient http;
  http.begin(client, ota.urlBinario);
  http.setTimeout(30000); // 30s timeout para download
  int httpCode = http.GET();
  
  if (httpCode != HTTP_CODE_OK) {
    Serial.println("❌ Erro download firmware: " + String(httpCode));
    ota.statusUpdate = "Erro no download: " + String(httpCode);
    ota.updateEmAndamento = false;
    registrarErroUpdate();
    http.end();
    configurarPinos(); // Restaura configuração
    return false;
  }
  
  int contentLength = http.getSize();
  WiFiClient *stream = http.getStreamPtr();
  
  if (!Update.begin(contentLength)) {
    Serial.println("❌ Erro ao iniciar update: " + String(Update.getError()));
    ota.statusUpdate = "Erro ao iniciar update";
    ota.updateEmAndamento = false;
    registrarErroUpdate();
    http.end();
    configurarPinos();
    return false;
  }
  
  ota.statusUpdate = "Fazendo download...";
  Serial.println("📦 Baixando firmware: " + String(contentLength) + " bytes");
  
  size_t written = 0;
  uint8_t buffer[1024];
  
  while (http.connected() && written < contentLength) {
    int bytesRead = stream->readBytes(buffer, sizeof(buffer));
    if (bytesRead > 0) {
      if (Update.write(buffer, bytesRead) != bytesRead) {
        Serial.println("❌ Erro escrita update");
        ota.statusUpdate = "Erro na escrita";
        break;
      }
      written += bytesRead;
      ota.progressoUpdate = (written * 100) / contentLength;
      
      if (written % 20480 == 0) { // Log a cada 20KB
        Serial.printf("📦 OTA: %d%% (%d/%d bytes)\n", ota.progressoUpdate, written, contentLength);
        ota.statusUpdate = "Baixando: " + String(ota.progressoUpdate) + "%";
      }
    }
  }
  
  http.end();
  
  if (Update.end()) {
    if (Update.isFinished()) {
      Serial.println("✅ OTA concluído com sucesso!");
      ota.statusUpdate = "Update concluído! Reiniciando...";
      registrarUpdateConcluido();
      
      // Toca som de sucesso antes de reiniciar
      tocarAudio("gas_ativado");
      delay(2000);
      
      ESP.restart();
      return true;
    } else {
      Serial.println("❌ Update não finalizado");
      ota.statusUpdate = "Update incompleto";
    }
  } else {
    Serial.println("❌ Erro no update: " + String(Update.getError()));
    ota.statusUpdate = "Erro: " + String(Update.getError());
  }
  
  ota.updateEmAndamento = false;
  ota.updateDisponivel = false;
  registrarErroUpdate();
  configurarPinos(); // Restaura configuração
  return false;
}

// ==================== REGISTRO DE EVENTOS OTA ====================
bool registrarUpdateDisponivel() {
  StaticJsonDocument<256> doc;
  doc["evento"] = "UPDATE_DISPONIVEL";
  doc["versaoAtual"] = centralID.versaoFirmware;
  doc["versaoNova"] = ota.versaoDisponivel;
  doc["changelog"] = ota.changelogUpdate;
  doc["obrigatorio"] = ota.updateObrigatorio;
  doc["timestamp"] = millis();
  doc["centralId"] = centralID.id;
  
  String dados;
  serializeJson(doc, dados);
  
  return enviarDadosFirebase("ota/historico/" + centralID.id + "/" + String(millis()), dados);
}

bool registrarInicioUpdate() {
  StaticJsonDocument<256> doc;
  doc["evento"] = "UPDATE_INICIADO";
  doc["versaoAtual"] = centralID.versaoFirmware;
  doc["versaoNova"] = ota.versaoDisponivel;
  doc["timestamp"] = millis();
  doc["status"] = "EM_ANDAMENTO";
  doc["centralId"] = centralID.id;
  
  String dados;
  serializeJson(doc, dados);
  
  return enviarDadosFirebase("ota/status/" + centralID.id, dados);
}

bool registrarUpdateConcluido() {
  StaticJsonDocument<256> doc;
  doc["evento"] = "UPDATE_CONCLUIDO";
  doc["versaoAnterior"] = centralID.versaoFirmware;
  doc["versaoNova"] = ota.versaoDisponivel;
  doc["timestamp"] = millis();
  doc["sucesso"] = true;
  doc["duracao"] = millis() - ota.timestampUpdate;
  doc["centralId"] = centralID.id;
  
  String dados;
  serializeJson(doc, dados);
  
  return enviarDadosFirebase("ota/historico/" + centralID.id + "/" + String(millis()), dados);
}

bool registrarErroUpdate() {
  StaticJsonDocument<256> doc;
  doc["evento"] = "UPDATE_ERRO";
  doc["versaoAtual"] = centralID.versaoFirmware;
  doc["versaoTentativa"] = ota.versaoDisponivel;
  doc["erro"] = ota.statusUpdate;
  doc["timestamp"] = millis();
  doc["sucesso"] = false;
  doc["centralId"] = centralID.id;
  
  String dados;
  serializeJson(doc, dados);
  
  return enviarDadosFirebase("ota/historico/" + centralID.id + "/" + String(millis()), dados);
}

// ==================== CONFIGURAÇÃO SERVIDOR WEB EXPANDIDO ====================
void configurarServidorWebExpandido() {
  // ==================== PÁGINAS PRINCIPAIS ====================
  server.on("/", HTTP_GET, handleRoot);
  server.on("/login", HTTP_GET, handleLogin);
  server.on("/login", HTTP_POST, handleLoginAPI);
  server.on("/logout", HTTP_GET, handleLogout);
  
  // ==================== CONFIGURAÇÃO INICIAL ====================
  server.on("/configuracao", HTTP_GET, handleConfiguracaoInicial);
  server.on("/estabelecimento", HTTP_GET, handleEstabelecimento);
  server.on("/estabelecimento", HTTP_POST, handleEstabelecimento);
  
  // ==================== APIS CLIENTE (APPS) ====================
  server.on("/api/cliente/login", HTTP_POST, handleClienteLogin);
  server.on("/api/cliente/status", HTTP_GET, handleClienteStatusCompleto);
  server.on("/api/cliente/historico", HTTP_GET, handleClienteHistorico);
  server.on("/api/cliente/comando", HTTP_POST, handleClienteComando);
  
  // ==================== PÁGINAS DE ADMINISTRAÇÃO ====================
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/config", HTTP_GET, handleConfigGet);
  server.on("/config", HTTP_POST, handleConfigPost);
  server.on("/manutencao", HTTP_GET, handleManutencao);
  server.on("/manutencao", HTTP_POST, handleManutencao);
  server.on("/wifi", HTTP_GET, handleWiFiConfig);
  server.on("/wifi", HTTP_POST, handleWiFiConfig);
  server.on("/teste", HTTP_GET, handleTeste);
  server.on("/teste", HTTP_POST, handleTeste);
  
  // ==================== AÇÕES DO SISTEMA ====================
  server.on("/reset", HTTP_POST, handleReset);
  server.on("/gas-extra", HTTP_POST, handleGasExtra);
  server.on("/wifi-reset", HTTP_POST, handleWiFiReset);
  
  // ==================== HANDLERS NOT FOUND ====================
  server.onNotFound([]() {
    server.send(404, "text/html", F("<!DOCTYPE html><html><head><title>404 - UPFIRE</title></head><body><h1>Página não encontrada</h1><a href='/'>Voltar ao início</a></body></html>"));
  });
  
  server.begin();
  Serial.println("🌐 Servidor Web iniciado na porta 80");
  Serial.println("🔐 Login: senha = " + security.senhaWeb);
}

// ==================== PÁGINA PRINCIPAL CORRIGIDA ====================
void handleRoot() {
  if (!verificarLogin()) {
    server.sendHeader("Location", "/login");
    server.send(302, "text/plain", "");
    return;
  }
  
  String html = F("<!DOCTYPE html><html><head><meta charset='UTF-8'>");
  html += F("<meta name='viewport' content='width=device-width, initial-scale=1.0'>");
  html += F("<title>🔥 Central UPFIRE - Dashboard</title>");
  html += F("<style>");
  html += F("*{margin:0;padding:0;box-sizing:border-box}");
  html += F("body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',sans-serif;background:linear-gradient(135deg,#667eea 0%,#764ba2 100%);color:white;min-height:100vh}");
  html += F(".container{max-width:1200px;margin:0 auto;padding:20px}");
  html += F(".header{text-align:center;padding:30px;background:rgba(255,255,255,0.1);border-radius:20px;margin-bottom:30px;backdrop-filter:blur(10px)}");
  html += F(".logo{font-size:3em;font-weight:bold;margin-bottom:10px;text-shadow:2px 2px 4px rgba(0,0,0,0.3)}");
  html += F(".subtitle{font-size:1.2em;opacity:0.9}");
  html += F(".card{background:rgba(255,255,255,0.1);padding:25px;border-radius:15px;backdrop-filter:blur(10px);border:1px solid rgba(255,255,255,0.2);margin:20px 0}");
  html += F(".btn{display:inline-block;padding:12px 20px;background:#e67e22;color:white;text-decoration:none;border-radius:8px;border:none;cursor:pointer;transition:all 0.3s;margin:5px}");
  html += F(".btn:hover{background:#d35400;transform:translateY(-2px)}");
  html += F(".normal{color:#4ade80}.danger{color:#ef4444}.warning{color:#fbbf24}");
  html += F("</style></head><body>");
  
  html += F("<div class='container'>");
  html += F("<div class='header'>");
  html += F("<div class='logo'>🔥 UPFIRE</div>");
  html += F("<div class='subtitle'>Central de Proteção Contra Incêndio</div>");
  
  if (centralID.nomeConfigurado && centralID.nomeEstabelecimento.length() > 0) {
    html += F("<div style='margin-top:15px;font-size:1.1em;background:rgba(255,255,255,0.2);padding:10px;border-radius:10px'>");
    html += centralID.nomeEstabelecimento;
    html += F("</div>");
  }
  
  html += F("</div>");
  
  // Status principal
  html += F("<div class='card'>");
  html += F("<h3>Status do Sistema</h3>");
  html += F("<p>Sistema: <span class='");
  html += estado.alarmeAtivo ? F("danger'>ALARME ATIVO") : F("normal'>NORMAL");
  html += F("</span></p>");
  html += F("<p>Gás: <span class='");
  html += estado.gasLiberado ? F("normal'>LIBERADO") : F("warning'>FECHADO");
  html += F("</span></p>");
  html += F("</div>");
  
  // Navegação
  html += F("<div style='text-align:center'>");
  html += F("<a href='/status' class='btn'>📊 Status</a>");
  html += F("<a href='/config' class='btn'>⚙️ Config</a>");
  html += F("<a href='/teste' class='btn'>🧪 Testes</a>");
  html += F("<a href='/logout' class='btn'>🚪 Sair</a>");
  html += F("</div>");
  
  // Rodapé
  html += F("<div style='text-align:center;margin:30px 0;opacity:0.7'>");
  html += F("<p>🔥 UPFIRE - Proteção Contra Incêndio v");
  html += centralID.versaoFirmware;
  html += F("</p>");
  html += F("<p>Central ID: ");
  html += centralID.id;
  html += F("</p>");
  html += F("</div>");
  
  html += F("</div></body></html>");
  
  server.send(200, "text/html", html);
}

// ==================== API LOGIN ====================
void handleLoginAPI() {
  String senha = server.arg("senha");
  
  if (senha == security.senhaWeb) {
    security.webLogado = true;
    security.tempoLogin = millis();
    security.sessionToken = gerarTokenSessao();
    
    // Registra login
    adicionarEventoGas("LOGIN_WEB", "AUTENTICADO");
    
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  } else {
    server.sendHeader("Location", "/login?erro=1");
    server.send(302, "text/plain", "");
  }
}

// ==================== LOGOUT ====================
void handleLogout() {
  security.webLogado = false;
  security.sessionToken = "";
  server.sendHeader("Location", "/login");
  server.send(302, "text/plain", "");
}

// ==================== HANDLERS DE AÇÕES ====================
void handleReset() {
  if (!verificarLogin()) {
    server.send(401, "application/json", "{\"error\":\"Não autorizado\"}");
    return;
  }
  
  if (estado.alarmeAtivo) {
    resetarSistema();
    server.send(200, "application/json", "{\"sucesso\":true,\"resultado\":\"Sistema resetado\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"Sistema não está em alarme\"}");
  }
}

void handleGasExtra() {
  if (!verificarLogin()) {
    server.send(401, "application/json", "{\"error\":\"Não autorizado\"}");
    return;
  }
  
  if (!estado.alarmeAtivo) {
    adicionarHoraGas();
    server.send(200, "application/json", "{\"sucesso\":true,\"resultado\":\"Hora extra adicionada\",\"horasExtras\":" + String(estado.horasGasExtras) + "}");
  } else {
    server.send(400, "application/json", "{\"error\":\"Sistema em alarme\"}");
  }
}

void handleWiFiReset() {
  if (!verificarLogin()) {
    server.send(401, "application/json", "{\"error\":\"Não autorizado\"}");
    return;
  }
  
  server.send(200, "application/json", "{\"sucesso\":true,\"resultado\":\"WiFi resetado, reiniciando...\"}");
  delay(1000);
  resetarWiFi();
}
// ==================== SISTEMA DE DISPLAY ====================
void atualizarDisplay() {
  if (millis() - ultimoUpdateTela < 1000) return;
  ultimoUpdateTela = millis();
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(WHITE);
  
  // Se em alarme, força tela de alarme
  if (estado.alarmeAtivo && telaAtual != TELA_ALARME) {
    telaAtual = TELA_ALARME;
  }
  
  switch (telaAtual) {
    case TELA_STATUS:     mostrarTelaStatus(); break;
    case TELA_HORARIO:    mostrarTelaHorario(); break;
    case TELA_WIFI:       mostrarTelaWiFi(); break;
    case TELA_GAS_TEMPO:  mostrarTelaGasTempo(); break;
    case TELA_CONFIG:     mostrarTelaConfig(); break;
    case TELA_MANUTENCAO: mostrarTelaManutencao(); break;
    case TELA_ALARME:     mostrarTelaAlarme(); break;
  }
  
  display.display();
}

void mostrarTelaEmpresa() {
  display.clearDisplay();
  display.setTextSize(2);
  display.setTextColor(WHITE);
  display.setCursor(15, 5);
  display.println("UPFIRE");
  display.setTextSize(1);
  display.setCursor(10, 30);
  display.println("PROTECAO CONTRA");
  display.setCursor(25, 45);
  display.println("INCENDIO");
  
  // Versão
  display.setCursor(80, 55);
  display.print("v");
  display.print(centralID.versaoFirmware);
  
  display.display();
  delay(3000);
}

void mostrarTelaStatus() {
  display.setCursor(0, 0);
  display.println("=== STATUS UPFIRE ===");
  
  // Nome do estabelecimento se configurado
  if (centralID.nomeConfigurado && centralID.nomeEstabelecimento.length() > 0) {
    display.setCursor(0, 10);
    display.print(centralID.nomeEstabelecimento.substring(0, 20));
  }
  
  display.setCursor(0, 20);
  if (estado.alarmeAtivo) {
    display.print("ALARME");
    if (estado.sistemaAtivo) {
      display.print(" ATIVO");
    }
  } else {
    display.print("Status: NORMAL");
  }
  
  // Horário atual
  struct tm timeinfo;
  if (getLocalTime(&timeinfo)) {
    display.setCursor(85, 20);
    display.printf("%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
  }
  
  display.setCursor(0, 30);
  display.print("Gas: ");
  display.print(estado.gasLiberado ? "ON" : "OFF");
  display.print(" H:");
  display.print(estado.gasHorarioAtivo ? "OK" : "X");
  display.print(" E:");
  display.print(estado.horasGasExtras);
  
  display.setCursor(0, 40);
  display.print("Exaust: ");
  display.print(estado.exaustorDesligado ? "OFF" : "ON");
  display.print(" Sens: ");
  display.print(estado.sensorGasAtivo ? "GAS!" : "OK");
  
  display.setCursor(0, 50);
  if (estado.audioAtivo) {
    display.print("Audio: ");
    display.print(audioAtual.substring(0, 8));
  } else {
    display.print("FB: ");
    display.print(firebase.conectado ? "OK" : "X");
    display.print(" OTA: ");
    display.print(ota.updateDisponivel ? "UPD" : "OK");
  }
  
  display.setCursor(0, 58);
  display.print("MENU:Tela CFG:");
  display.print(estado.alarmeAtivo ? "Reset" : "Acao");
}

void mostrarTelaHorario() {
  display.setCursor(0, 0);
  display.println("==== HORARIOS ====");
  
  struct tm timeinfo;
  if (getLocalTime(&timeinfo)) {
    display.setCursor(0, 12);
    display.printf("Agora: %02d:%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    
    display.setCursor(0, 22);
    display.printf("Data: %02d/%02d/%04d", timeinfo.tm_mday, timeinfo.tm_mon + 1, timeinfo.tm_year + 1900);
    
    // Dia da semana
    const char* diasSemana[] = {"Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sab"};
    display.setCursor(90, 22);
    display.print(diasSemana[timeinfo.tm_wday]);
  } else {
    display.setCursor(0, 12);
    display.println("Relogio: SEM SYNC");
    display.setCursor(0, 22);
    display.println("Aguardando NTP...");
  }
  
  display.setCursor(0, 35);
  display.printf("Gas: %02d:00 - %02d:00", config.horaLigarGas, config.horaDesligarGas);
  
  display.setCursor(0, 45);
  if (estado.horasGasExtras > 0) {
    display.printf("Extras: +%dh", estado.horasGasExtras);
  } else {
    display.print("Extras: 0h");
  }
  
  // Próximo evento
  display.setCursor(0, 55);
  if (getLocalTime(&timeinfo)) {
    int horaAtual = timeinfo.tm_hour;
    if (estado.gasHorarioAtivo) {
      int horasRestantes = config.horaDesligarGas - horaAtual;
      if (horasRestantes < 0) horasRestantes += 24;
      display.printf("Desliga em: %dh", horasRestantes);
    } else {
      int horasRestantes = config.horaLigarGas - horaAtual;
      if (horasRestantes <= 0) horasRestantes += 24;
      display.printf("Liga em: %dh", horasRestantes);
    }
  }
}

void mostrarTelaWiFi() {
  display.setCursor(0, 0);
  display.println("===== WiFi =====");
  
  if (estado.wifiConectado) {
    display.setCursor(0, 12);
    display.print("Status: CONECTADO");
    
    display.setCursor(0, 22);
    display.print("Rede: ");
    display.print(config.wifiSSID.substring(0, 12));
    
    display.setCursor(0, 32);
    display.print("IP: ");
    display.print(WiFi.localIP().toString().substring(0, 13));
    
    display.setCursor(0, 42);
    display.print("RSSI: ");
    display.print(WiFi.RSSI());
    display.print("dBm");
    
    // Qualidade do sinal
    int rssi = WiFi.RSSI();
    display.setCursor(85, 42);
    if (rssi > -50) display.print("OTIMO");
    else if (rssi > -60) display.print("BOM");
    else if (rssi > -70) display.print("MEDIO");
    else display.print("FRACO");
    
  } else {
    display.setCursor(0, 12);
    display.print("Status: AP MODE");
    
    display.setCursor(0, 22);
    display.print("AP: CENTRAL-UPFIRE");
    
    display.setCursor(0, 32);
    display.print("IP: 192.168.4.1");
    
    display.setCursor(0, 42);
    display.print("Senha: ");
    display.print(String(AP_PASS).substring(0, 8));
  }
  
  display.setCursor(0, 52);
  display.print("CFG: ");
  display.print(estado.wifiConectado ? "Reconectar" : "Aguardando");
  
  display.setCursor(0, 58);
  display.print("Hold 30s: Reset WiFi");
}

void mostrarTelaGasTempo() {
  display.setCursor(0, 0);
  display.println("=== TEMPO GAS ===");
  
  struct tm timeinfo;
  bool horarioValido = getLocalTime(&timeinfo);
  
  display.setCursor(0, 12);
  if (horarioValido) {
    display.printf("Agora: %02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
    
    // Barra visual do horário
    display.setCursor(70, 12);
    int horaAtual = timeinfo.tm_hour;
    if (horaAtual >= config.horaLigarGas && horaAtual < config.horaDesligarGas) {
      display.print("[====]");
    } else {
      display.print("[----]");
    }
  } else {
    display.print("Agora: --:--");
  }
  
  display.setCursor(0, 25);
  display.printf("Periodo: %02d:00-%02d:00", config.horaLigarGas, config.horaDesligarGas);
  
  display.setCursor(0, 35);
  display.print("Status: ");
  if (estado.gasHorarioAtivo) {
    display.print("ATIVO");
  } else {
    display.print("INATIVO");
  }
  
  // Condições para liberação do gás
  display.setCursor(0, 45);
  display.print("Exaust:");
  display.print(estado.exaustoresLigados ? "OK" : "X");
  display.print(" Sens:");
  display.print(estado.sensorGasAtivo ? "GAS" : "OK");
  display.print(" Sist:");
  display.print(estado.sistemaAtivo ? "X" : "OK");
  
  display.setCursor(0, 55);
  display.print("Extras: ");
  display.print(estado.horasGasExtras);
  display.print("h");
  
  // Instruções
  display.setCursor(75, 55);
  display.print("CFG:+1h");
  
  display.setCursor(0, 58);
  display.print("Hold 10s: +1 hora");
}

void mostrarTelaConfig() {
  display.setCursor(0, 0);
  display.println("=== CONFIG ===");
  
  display.setCursor(0, 12);
  display.printf("Coifas: %d", config.numCoifas);
  display.printf(" Sap: %d", config.numSaponificantes);
  display.printf(" Gas: %d", config.numValvulasGas);
  
  display.setCursor(0, 22);
  display.printf("Delay: %ds", config.delayAcionamento);
  display.printf(" Damper: %ds", config.pulsoDampers);
  
  display.setCursor(0, 32);
  display.print("Audio: ");
  display.print(config.audioHabilitado ? "ON" : "OFF");
  display.print(" Modo: ");
  display.print(config.modoCoifasSeparadas ? "SEP" : "ALL");
  
  display.setCursor(0, 42);
  display.print("Controle: ");
  display.print(admin.permitirControleRemoto ? "ON" : "OFF");
  display.print(" OTA: ");
  display.print(ota.otaHabilitado ? "ON" : "OFF");
  
  // Central ID resumido
  display.setCursor(0, 52);
  display.print("ID: ");
  display.print(centralID.id.substring(7, 15)); // Últimos 8 chars
  
  display.setCursor(0, 58);
  display.print("CFG: Salvar config");
}

void mostrarTelaManutencao() {
  display.setCursor(0, 0);
  display.println("== MANUTENCAO ==");
  
  unsigned long diasAtual = millis() / 86400000;
  
  display.setCursor(0, 12);
  display.print("Saponif: ");
  if (config.vencimentoSaponificante > diasAtual) {
    long diasRestantes = config.vencimentoSaponificante - diasAtual;
    if (diasRestantes > 999) {
      display.print("OK");
    } else {
      display.print(diasRestantes);
      display.print("d");
    }
  } else {
    display.print("VENC!");
  }
  
  display.setCursor(0, 22);
  display.print("CO2: ");
  if (config.vencimentoCO2 > diasAtual) {
    long diasRestantes = config.vencimentoCO2 - diasAtual;
    if (diasRestantes > 999) {
      display.print("OK");
    } else {
      display.print(diasRestantes);
      display.print("d");
    }
  } else {
    display.print("VENC!");
  }
  
  display.setCursor(0, 32);
  display.print("Preventiva: ");
  if (config.proximaPreventiva > diasAtual) {
    long diasRestantes = config.proximaPreventiva - diasAtual;
    if (diasRestantes > 999) {
      display.print("OK");
    } else {
      display.print(diasRestantes);
      display.print("d");
    }
  } else {
    display.print("ATRASO!");
  }
  
  display.setCursor(0, 42);
  display.print("Dampers: ");
  display.print(estado.dampersAbertos ? "ABERTOS" : "FECHADOS");
  
  // Uptime
  display.setCursor(0, 52);
  unsigned long uptimeHoras = millis() / 3600000;
  display.print("Uptime: ");
  if (uptimeHoras > 24) {
    display.print(uptimeHoras / 24);
    display.print("d");
  } else {
    display.print(uptimeHoras);
    display.print("h");
  }
  
  display.setCursor(0, 58);
  display.print("CFG: Teste sirene");
}

void mostrarTelaAlarme() {
  static bool pisca = false;
  pisca = !pisca;
  
  if (pisca) {
    display.setTextSize(2);
    display.setCursor(10, 5);
    display.println("ALARME");
    
    display.setTextSize(1);
    display.setCursor(15, 25);
    if (estado.sistemaAtivo) {
      display.println("EXTINCAO ATIVA!");
    } else {
      unsigned long restante = (config.delayAcionamento * 1000 - (millis() - estado.tempoInicioAlarme)) / 1000;
      if (restante > 0 && restante < 999) {
        display.printf("T-%02ld SEGUNDOS", restante);
      } else {
        display.println("PREPARANDO...");
      }
    }
    
    display.setCursor(0, 40);
    if (estado.coifaAcionada > 0) {
      display.printf("COIFA %d", estado.coifaAcionada);
    } else {
      display.print("SENSOR GAS");
    }
    
    // Status dos equipamentos
    display.setCursor(50, 40);
    display.print("EX:");
    display.print(estado.exaustorDesligado ? "OFF" : "ON");
    
    display.setCursor(0, 50);
    display.print("CO2:");
    display.print(estado.sistemaAtivo ? "ON" : "OFF");
    display.print(" SAP:");
    display.print(estado.sistemaAtivo ? "ON" : "OFF");
    display.print(" SIR:");
    display.print(estado.sireneAtiva ? "ON" : "OFF");
  }
  
  display.setCursor(0, 58);
  display.setTextSize(1);
  display.print("CFG: RESET SISTEMA");
}

// ==================== FUNÇÕES DE TESTE INDIVIDUAIS ====================
void testeValvula(int num) {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 TESTE VÁLVULA " + String(num));
  
  int pino = 0;
  switch (num) {
    case 1: pino = PIN_VALVULA_GAS1; break;
    case 2: pino = PIN_VALVULA_GAS2; break;
    case 3: pino = PIN_VALVULA_GAS3; break;
    default: return;
  }
  
  // Abre válvula
  digitalWrite(pino, LOW);
  Serial.println("✅ Válvula " + String(num) + " ABERTA");
  
  delay(3000); // 3 segundos
  
  // Fecha válvula
  digitalWrite(pino, HIGH);
  Serial.println("⛔ Válvula " + String(num) + " FECHADA");
  
  // Registra teste
  adicionarEventoGas("TESTE_VALVULA_" + String(num), "TECNICO");
  atualizarStatusTeste("VALVULA_" + String(num), true);
}

void testeSaponificante(int num) {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 TESTE SAPONIFICANTE " + String(num));
  
  int pino = 0;
  switch (num) {
    case 1: pino = PIN_SAPONIF_COIFA1; break;
    case 2: pino = PIN_SAPONIF_COIFA2; break;
    case 3: pino = PIN_SAPONIF_COIFA3; break;
    default: return;
  }
  
  // Ativa saponificante
  digitalWrite(pino, LOW);
  Serial.println("✅ Saponificante " + String(num) + " ATIVADO");
  
  delay(2000); // 2 segundos
  
  // Desativa saponificante
  digitalWrite(pino, HIGH);
  Serial.println("⛔ Saponificante " + String(num) + " DESATIVADO");
  
  // Registra teste
  adicionarEventoGas("TESTE_SAPONIFICANTE_" + String(num), "TECNICO");
  atualizarStatusTeste("SAPONIFICANTE_" + String(num), true);
}

void testeCO2() {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 TESTE CO2");
  
  // Ativa CO2
  digitalWrite(PIN_CO2, LOW);
  Serial.println("✅ CO2 ATIVADO");
  
  delay(1500); // 1.5 segundos
  
  // Desativa CO2
  digitalWrite(PIN_CO2, HIGH);
  Serial.println("⛔ CO2 DESATIVADO");
  
  // Registra teste
  adicionarEventoGas("TESTE_CO2", "TECNICO");
  atualizarStatusTeste("CO2", true);
}

void testeDampers() {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 TESTE DAMPERS");
  
  // Abre dampers
  digitalWrite(PIN_DAMPERS, LOW);
  Serial.println("✅ DAMPERS ABERTOS");
  
  delay(config.pulsoDampers * 1000);
  
  // Fecha dampers
  digitalWrite(PIN_DAMPERS, HIGH);
  Serial.println("⛔ DAMPERS FECHADOS");
  
  // Registra teste
  adicionarEventoGas("TESTE_DAMPERS", "TECNICO");
  atualizarStatusTeste("DAMPERS", true);
}

void testeSirene() {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 TESTE SIRENE");
  
  // Liga sirene
  digitalWrite(PIN_SIRENE, HIGH);
  Serial.println("✅ SIRENE LIGADA");
  
  delay(2000); // 2 segundos
  
  // Desliga sirene
  digitalWrite(PIN_SIRENE, LOW);
  Serial.println("⛔ SIRENE DESLIGADA");
  
  // Registra teste
  adicionarEventoGas("TESTE_SIRENE", "TECNICO");
  atualizarStatusTeste("SIRENE", true);
}

void testeExaustor() {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 TESTE EXAUSTOR");
  
  // Desliga exaustor
  digitalWrite(PIN_EXAUSTOR_CTRL, LOW);
  Serial.println("⛔ EXAUSTOR DESLIGADO");
  
  delay(3000); // 3 segundos
  
  // Liga exaustor novamente
  digitalWrite(PIN_EXAUSTOR_CTRL, HIGH);
  Serial.println("✅ EXAUSTOR RELIGADO");
  
  // Registra teste
  adicionarEventoGas("TESTE_EXAUSTOR", "TECNICO");
  atualizarStatusTeste("EXAUSTOR", true);
}

void testeAudioAlarme() {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 TESTE ÁUDIO ALARME");
  tocarAudio("alarme_incendio");
  
  // Registra teste
  adicionarEventoGas("TESTE_AUDIO_ALARME", "TECNICO");
  atualizarStatusTeste("AUDIO", true);
}

void testeSequenciaCompleta() {
  if (estado.alarmeAtivo) return;
  
  Serial.println("🧪 INICIANDO SEQUÊNCIA COMPLETA DE TESTES");
  
  // Registra início
  adicionarEventoGas("TESTE_SEQUENCIA_INICIADO", "TECNICO");
  
  // Toca áudio de início
  tocarAudio("gas_ativado");
  delay(2000);
  
  // 1. Teste do exaustor
  Serial.println("1/7 - Testando exaustor...");
  testeExaustor();
  delay(1000);
  
  // 2. Teste das válvulas
  Serial.println("2/7 - Testando válvulas...");
  for (int i = 1; i <= config.numValvulasGas; i++) {
    testeValvula(i);
    delay(500);
  }
  delay(1000);
  
  // 3. Teste dos saponificantes
  Serial.println("3/7 - Testando saponificantes...");
  for (int i = 1; i <= config.numSaponificantes; i++) {
    testeSaponificante(i);
    delay(500);
  }
  delay(1000);
  
  // 4. Teste CO2
  Serial.println("4/7 - Testando CO2...");
  testeCO2();
  delay(1000);
  
  // 5. Teste dampers
  Serial.println("5/7 - Testando dampers...");
  testeDampers();
  delay(1000);
  
  // 6. Teste sirene
  Serial.println("6/7 - Testando sirene...");
  testeSirene();
  delay(1000);
  
  // 7. Teste áudio
  Serial.println("7/7 - Testando sistema de áudio...");
  testeAudioAlarme();
  delay(3000);
  
  // Finalização
  Serial.println("✅ SEQUÊNCIA COMPLETA FINALIZADA");
  tocarAudio("gas_ativado"); // Som de sucesso
  
  // Registra conclusão
  adicionarEventoGas("TESTE_SEQUENCIA_CONCLUIDO", "TECNICO");
}

void pararTodosTestes() {
  Serial.println("🛑 PARANDO TODOS OS TESTES");
  
  // Para áudio
  pararAudio();
  
  // Desliga todos os relés (estado seguro)
  desligarTodosReles();
  
  // Liga exaustor (segurança)
  digitalWrite(PIN_EXAUSTOR_CTRL, HIGH);
  estado.exaustorDesligado = false;
  
  // Controla válvulas conforme estado normal
  controlarValvulasGas();
  
  Serial.println("✅ Todos os testes interrompidos - Sistema em estado seguro");
  
  // Registra parada
  adicionarEventoGas("TODOS_TESTES_PARADOS", "TECNICO");
}

// ==================== HANDLERS SIMPLIFICADOS ====================
void handleLogin() {
  String html = F("<!DOCTYPE html><html><head><meta charset='UTF-8'>");
  html += F("<title>🔐 Login - UPFIRE</title>");
  html += F("<style>body{font-family:Arial;text-align:center;padding:50px;background:#667eea;color:white}");
  html += F(".form{max-width:400px;margin:0 auto;background:rgba(255,255,255,0.1);padding:30px;border-radius:15px}");
  html += F("input{width:100%;padding:10px;margin:10px 0;border:none;border-radius:5px}");
  html += F(".btn{width:100%;padding:15px;background:#e67e22;color:white;border:none;border-radius:5px;cursor:pointer}");
  html += F("</style></head><body>");
  html += F("<div class='form'>");
  html += F("<h1>🔥 CENTRAL UPFIRE</h1>");
  if (server.hasArg("erro")) {
    html += F("<p style='color:#ff6b6b'>Senha incorreta!</p>");
  }
  html += F("<form method='POST'>");
  html += F("<input type='password' name='senha' placeholder='Digite a senha' required>");
  html += F("<button type='submit' class='btn'>ENTRAR</button>");
  html += F("</form>");
  html += F("<p>Central ID: ");
  html += centralID.id.substring(7, 15);
  html += F("</p></div></body></html>");
  
  server.send(200, "text/html", html);
}

void handleStatus() {
  if (!verificarLogin()) {
    server.sendHeader("Location", "/login");
    server.send(302, "text/plain", "");
    return;
  }
  
  String html = F("<!DOCTYPE html><html><head><meta charset='UTF-8'>");
  html += F("<title>Status - UPFIRE</title>");
  html += F("<style>body{font-family:Arial;padding:20px;background:#f0f0f0}");
  html += F(".card{background:white;padding:20px;margin:10px 0;border-radius:10px;box-shadow:0 2px 10px rgba(0,0,0,0.1)}");
  html += F(".normal{color:#27ae60}.danger{color:#e74c3c}.warning{color:#f39c12}");
  html += F("</style></head><body>");
  html += F("<h1>📊 Status do Sistema</h1>");
  html += F("<div class='card'>");
  html += F("<h3>Estados Principais</h3>");
  html += F("<p>Alarme: <span class='");
  html += estado.alarmeAtivo ? F("danger'>ATIVO") : F("normal'>NORMAL");
  html += F("</span></p>");
  html += F("<p>Gás: <span class='");
  html += estado.gasLiberado ? F("normal'>LIBERADO") : F("warning'>FECHADO");
  html += F("</span></p>");
  html += F("<p>Exaustor: <span class='");
  html += estado.exaustorDesligado ? F("danger'>DESLIGADO") : F("normal'>LIGADO");
  html += F("</span></p>");
  html += F("</div>");
  html += F("<a href='/'>← Voltar</a>");
  html += F("</body></html>");
  
  server.send(200, "text/html", html);
}

void handleConfigGet() {
  if (!verificarLogin()) {
    server.sendHeader("Location", "/login");
    server.send(302, "text/plain", "");
    return;
  }
  
  String html = F("<!DOCTYPE html><html><head><meta charset='UTF-8'>");
  html += F("<title>Configurações - UPFIRE</title>");
  html += F("<style>body{font-family:Arial;padding:20px;background:#f0f0f0}");
  html += F("input,select{width:100%;padding:10px;margin:5px 0;border:1px solid #ccc;border-radius:5px}");
  html += F(".btn{width:100%;padding:15px;background:#27ae60;color:white;border:none;border-radius:5px;cursor:pointer}");
  html += F("</style></head><body>");
  html += F("<h1>⚙️ Configurações</h1>");
  html += F("<form method='POST'>");
  html += F("<label>Número de Coifas:</label>");
  html += F("<select name='numCoifas'>");
  for (int i = 1; i <= 6; i++) {
    html += F("<option value='");
    html += String(i);
    html += F("'");
    if (i == config.numCoifas) html += F(" selected");
    html += F(">");
    html += String
