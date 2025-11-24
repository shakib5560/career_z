// main.cpp (Groq API Version)
#include <iostream>
#include <string>
#include <vector>
#include <cstdlib>
#include <sstream>
#include <curl/curl.h>
#include <libpq-fe.h>

#include <nlohmann/json.hpp>
using json = nlohmann::json;

// ---------------- CURL CALLBACK ----------------
static size_t write_callback(void* contents, size_t size, size_t nmemb, void* userp) {
    size_t total = size * nmemb;
    std::string* s = static_cast<std::string*>(userp);
    s->append(static_cast<char*>(contents), total);
    return total;
}

// ---------------- POST JSON ----------------
std::string post_json(const std::string& url, const std::string& bearer, const std::string& body) {
    CURL* curl = curl_easy_init();
    if (!curl) throw std::runtime_error("Failed to initialize CURL");

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    std::string auth = "Authorization: Bearer " + bearer;
    headers = curl_slist_append(headers, auth.c_str());

    std::string response;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);

    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        std::string err = "curl_easy_perform() failed: ";
        err += curl_easy_strerror(res);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        throw std::runtime_error(err);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return response;
}

// ---------------- GROQ AI REQUEST ----------------
std::string generate_suggestion_with_groq(
    const std::vector<std::string>& answers,
    const std::string& api_key
) {
    const std::string GROQ_URL = "https://api.groq.com/openai/v1/chat/completions";

json request;
request["model"] = "llama-3.1-8b-instant";   // update this


    json messages = json::array();
    messages.push_back({
        {"role", "system"},
        {"content", "You are Career_Z. Based on user answers, provide a career suggestion and 3 next steps."}
    });

    std::ostringstream prompt;
    prompt << "User answers:\n";
    for (size_t i = 0; i < answers.size(); ++i) {
        prompt << "Q" << (i+1) << ": " << answers[i] << "\n";
    }

    messages.push_back({
        {"role", "user"},
        {"content", prompt.str()}
    });

    request["messages"] = messages;
    request["max_tokens"] = 400;

    std::string resp = post_json(GROQ_URL, api_key, request.dump());
    json j = json::parse(resp);

    if (j.contains("choices") && !j["choices"].empty()) {
        return j["choices"][0]["message"]["content"].get<std::string>();
    }

    return resp;
}

// ---------------- DATABASE SAVE ----------------
void save_to_db(
    const std::string& conninfo,
    const std::string& username,
    const std::vector<std::string>& answers,
    const std::string& suggestion
) {
    PGconn* conn = PQconnectdb(conninfo.c_str());
    if (PQstatus(conn) != CONNECTION_OK) {
        std::string err = PQerrorMessage(conn);
        PQfinish(conn);
        throw std::runtime_error("Connection failed: " + err);
    }

    const char* paramValues[6];
    paramValues[0] = username.c_str();
    paramValues[1] = answers.size() > 0 ? answers[0].c_str() : "";
    paramValues[2] = answers.size() > 1 ? answers[1].c_str() : "";
    paramValues[3] = answers.size() > 2 ? answers[2].c_str() : "";
    paramValues[4] = answers.size() > 3 ? answers[3].c_str() : "";
    paramValues[5] = suggestion.c_str();

    const int paramFormats[6] = {0,0,0,0,0,0};

    PGresult* res = PQexecParams(conn,
        "INSERT INTO career_suggestions (username, q1, q2, q3, q4, suggestion) VALUES ($1,$2,$3,$4,$5,$6)",
        6,
        nullptr,
        paramValues,
        nullptr,
        paramFormats,
        0
    );

    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        std::string err = PQerrorMessage(conn);
        PQclear(res);
        PQfinish(conn);
        throw std::runtime_error("Insert failed: " + err);
    }

    PQclear(res);
    PQfinish(conn);
}

// ---------------- MAIN ----------------
int main() {
    try {
        const char* api_key_env = std::getenv("GROQ_API_KEY");
        const char* db_url_env = std::getenv("NEON_DATABASE_URL");

        if (!api_key_env || !db_url_env) {
            std::cerr << "ERROR: Set GROQ_API_KEY and NEON_DATABASE_URL in .env\n";
            return 1;
        }

        std::string api_key(api_key_env);
        std::string db_url(db_url_env);

        std::cout << "Welcome to Career_Z\n";
        std::cout << "Enter your display name: ";
        std::string username;
        std::getline(std::cin, username);

        std::vector<std::string> questions = {
            "1) Your top 2 technical or non-technical skills?",
            "2) What subjects or activities excite you the most?",
            "3) Ideal work environment (startup/corporate/remote/etc)?",
            "4) Your priority (location, time, budget, family)?"
        };

        std::vector<std::string> answers;
        for (auto& q : questions) {
            std::cout << q << "\n> ";
            std::string ans;
            std::getline(std::cin, ans);
            answers.push_back(ans);
        }

        std::cout << "\nGenerating recommendation using Groq...\n";
        std::string suggestion = generate_suggestion_with_groq(answers, api_key);

        std::cout << "\n=== Career Suggestion ===\n";
        std::cout << suggestion << "\n";
        std::cout << "=========================\n";

        std::cout << "Saving to database...\n";
        save_to_db(db_url, username, answers, suggestion);

        std::cout << "Saved. Goodbye!\n";

    } catch (const std::exception& ex) {
        std::cerr << "Fatal error: " << ex.what() << "\n";
        return 2;
    }

    return 0;
}
